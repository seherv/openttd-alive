# Line board: the timetable in pages and the line's diagram

Picked 2026-12-16 (user): "1 as the default and 2 as an alternative view you toggle somehow". 1 is the bars board in
pages, 2 the station timetable in pages. The road to the pick is in [line-window-look.md](line-window-look.md). The
pictures are drawn by `tools/mockups/line_pages.py`.

It replaces the times list and the stop strip of the line window ([line-windows.md](line-windows.md),
[line-strip.md](line-strip.md)). Everything else those pages say stays in force.

The parts around the board were rearranged on 2026-12-17: header, Leave row and problem rows are now as in
[line-period-window.md](line-period-window.md), which names the cases below it changes.

## Look

From top to bottom, in the whole window, which a line shows once it has a vehicle of the player's own:

1. Header. Left: badge, vehicle and count, the buttons buy, replace and rename, and under the count "needs 10" or
   "Timetable changes run from tomorrow", each on its own line. Right: three problem rows, on the same three lines.
2. Leave row: "Leave", the pace, "from 05:30 to 23:00", Night, then Add time, Remove time and Mirror while the times are
   typed. The two view buttons stand at the right end, the pressed one is the view shown.
3. Pager: an arrow at each side and a button a page, "05 to 11" with that page's day drawn small beside it.
4. Board: one page of the day, as bars or as a station timetable. The minute's colour speaks of tomorrow (white, orange
   when no vehicle will run it, muted outside the hours). The bar, or the small number beside the minute, speaks of
   yesterday. The two never hide each other.
5. Route row, the line's diagram with its order rows, one row of order tools.

In the half window (no vehicle, or another company's line) the board is followed by the diagram with the stops' names.

## Blueprint

### Cases

Board, both views:

| # | State | Shows |
|---|---|---|
| 1 | 20 minutes apart, 2 ends | every minute labelled, riders over each bar, or small beside the minute |
| 2 | 5 minutes apart, 2 ends | bars: labels on the quarters, a number over every bar where most fit, else on the peaks. Timetable: riders only where people were left behind |
| 3 | one lane (a one-way loop) | bars: the lane takes the whole height. Timetable: the band takes the whole width |
| 4 | a loop run both ways | signs "Plaza Mayor, clockwise via Mercado" and the same for the other way |
| 5 | typed times, uneven, some 1 minute apart | bars: close bars get narrower and keep a third of the gap between them, labels where they fit. Timetable: labels pushed right past the one before, then back left from the row's end |
| 6 | an hour with more typed times than its row holds | timetable: as many as fit, then "+12", a mark of its own: orange when any it hides is orange, each click picks the next one it hides |
| 7 | no vehicle will run it tomorrow | orange minute. An orange tick on the floor line when its label has no room, never under it, where other labels stand. A bar too when it ran yesterday |
| 8 | people left behind yesterday, 10 or more | an orange cap on the bar, orange riders in the timetable |
| 9 | a departure outside the service hours (typed) | muted minute |
| 10 | freight on call: ran with a load, stayed in, not due yet | bar by its load, a short muted dash at the foot or beside the minute where a number would have room, no mark at all |
| 11 | freight on fixed times | bars by load |
| 12 | ran with nobody on, no record of yesterday (a new line) | "0" and no bar, no number and no bar |
| 13 | an end with no departures, or too few stops | `TimetableEmptyText` in that end's part of the board |
| 13b | no stops left, also after a save is loaded | the empty text alone, with no signs |
| 13a | no vehicles left | every minute orange. Yesterday's record still counts people or freight, whichever it took |
| 14 | the picked departure | white bar or lighter cell, "08:10 103 people 24 left behind" at the right of the end's head |
| 15 | the picked departure is on another page, or gone | another page: kept, its words stay at the head, since they carry the time. Gone: forgotten |
| 16 | the pointer over a departure | the same words in a tooltip |
| 17 | now on this page, on another, outside the hours | a thin white line and a lit hour, the same line in the pager, no line |
| 17a | an end picked with no departure (typed times, empty lane) | a click on the lane's ground picks the end, its sign gets a light edge, Add time goes there |

Pages:

| # | Service hours | Pages |
|---|---|---|
| 18 | 05:30 to 23:00, none leaves at 23:00 | 05 to 11, 11 to 17, 17 to 23 |
| 19 | the same, one leaves at 23:00 | 05 to 11, 11 to 17, 17 to 00 |
| 20 | the whole day, typed as equal hours (06:00 to 06:00) | 4 of 6 hours |
| 21 | 22:00 to 06:00 | 1 of 8 hours, or 9 hours in 2 pages of 4 and 5 when one leaves at 06:00. A single page greys both arrows |
| 22 | 06:00 to 08:00 | 1 of 2 hours, or of 3. Timetable rows keep the height six of them have |
| 23 | typed times outside the hours | the whole day from the opening hour, 4 pages |
| 23a | 05:30 to 05:20 | 4 pages from 05. The line's last departure, 05:10, stands in the first hour, where the clock puts it |
| 23b | an edit leaves fewer pages than the one shown | the last page |

Diagram:

| # | Line | Order rows | Diagram |
|---|---|---|---|
| 24 | there and back | typed stations, then the way back's rows | one rule with a mark at each typed station, lane down at its left, up at its right. The return rule's column stays blank |
| 25 | one-way loop | typed stations | the same rule at the same place, and a return rule left of it that closes the ring from the last stop up to the first. The lane up stays blank |
| 26 | loop whose last order is its first stop again | typed stations, the last a repeat | the ring closes at that last row, with no mark there |
| 27 | loop both ways | typed stations, then the other way's rows | two rules, both lanes |
| 28 | depot, waypoint, condition, label between stations | its own row | the rule runs past it, no mark. A station only passed has a mark like any other |
| 29 | those rows before the first or after the last station | its own row | no rule beside it, except case 25's closing turn |
| 30 | made rows under the divider | grey rows | nothing beside them |
| 31 | one station, or none | 1 or 0 | one mark and no rule, or an empty column |
| 32 | a vehicle between two stops | none of its own | half way between the two rows. With vehicles standing at the stop it left it joins them, else those at the stop ahead |
| 32a | a vehicle on a loop's leg from the last stop to the first, or on a one-way loop any jump back up | none of its own | on the return rule at its middle. Run both ways, half a row under the middle going up, half a row above it going down |
| 32b | a vehicle on a ring's corner, at the first or the last stop | none of its own | the rule breaks where its picture stands, as it does on the return rule. What is left between it and a stop's mark is dropped when it is no longer than a mark |
| 33 | more stops than the rows shown | scrolls | scrolls with the rows, a rule runs on past the edge |
| 34 | a row picked, a row dragged | lit, or a drop mark | drawn over the lit ground |
| 35 | half window | its own list: the stops alone | the same, one row a stop |
| 36 | a loop that turns anticlockwise on the map | names at the right as always | as any other loop. Its ways' names say which way it turns |
| 37 | right-to-left text | names at the left | the box stands at the right, mirrored |
| 38 | orders edited while the game is paused | the new rows at once | the marks move with them, since both read the orders |
| 39 | a train or tram line | as 24 to 27 | each mark is a plate with the line's letters and the stop's number, the rule under its letters. A station called at twice has one number. Every plate is as wide as the widest |
| 40 | a plate at a stop that does not serve the line | its row | the letters' ground is red, as a round mark is |

Left out: two different stop lists on a loop run both ways. The other way is the typed stations reversed, always.

### Parts

1. `LineDay` (`src/peeps/peep_line_day.cpp`, plain data with no window): the departures of a timetable with yesterday's
   record on each, the day's pages, and the day's tallest bar, which sets the scale. Made at each
   rebuild.
2. The board (same file): one function a view that fills a list of `LineDayMark` (the box to hit, the departure, what is
   written). Draw, click, tooltip and the console print read that list.
3. The pager (same file): the buttons' boxes and the small day in each.
4. `LineTimetablePanel` (stays in `peep_line_gui.cpp`): the widgets, the page shown, the pick, every click, and the one
   `LineDiagram`. A timer of 250 ms updates it and dirties the list it stands in, whose widget the host names.
5. `LineDiagram` (`src/peeps/peep_line_diagram.cpp`, the old strip): the stops with their rows, the vehicles, lanes,
   marks and rules. It draws and answers hits at the side of rows that somebody else places.
6. Order list (`OrdersWindow::DrawLineOrderList`): the rows, beside the diagram.
7. The half window's own list, its scrollbar and its resize box (`LineWindow`). The whole window does not have them.
8. Setting `gui.line_timetable_view`: bars or timetable, for every line window on this computer.
9. Wheel: `OrdersWindow` and `LineWindow` pass `OnMouseWheel` to the panel.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| A departure's box, its click, tooltip and console print | the board's marks | all read one list, made for the board's rectangle |
| Bars and the small bars in the pager | `LineDay` | one array of cells and one tallest bar. In the pager orange is drawn last, two ends share its pixels |
| The page a minute is on | `LineDay::PageOf` | the board, the pager, the now line and the pick all ask it |
| Which view is drawn and which button is pressed | the setting | the buttons' state is set from it at each rebuild |
| Board height in both views | the widget | it is the taller of the two views' needs, fixed, so a turn of view moves nothing |
| Pager and board columns | none | the pager's buttons share the width evenly, the board's hours too, and no line runs from one to the other |
| Room for Add time, Remove time, Mirror | the Leave row | their plane keeps its size and goes blank in the other modes |
| A stop and its order row | `LineDiagram` | it reads its stops and their rows from the typed orders, as the list does, never from `line.stops`, which lags an edit while paused |
| Scroll of the diagram and the rows | the list's scrollbar | the diagram takes the first row shown as an argument |
| Click and tooltip on the list | `OrdersWindow` | first the modes that pick a target order, then the diagram, and only a miss there is the row |
| Where the names start, and how far the stops' marks stand from them | `DiagramLayout` | one set of columns for every shape. What a shape does not use stays blank. Only a train or tram line's plates widen the marks' column, by the line's letters |
| A problem row's text and its button | `StatusButtonWidth()` | the widest button any problem can have, whichever problems show, so the column, the text's cut and "+1 more" stay put |
| The badge with its buttons, "needs 10" and the note about tomorrow | `StatusRow()` | one problem row's line each, the same three lines the problems beside them stand on |
| Window width and the problem rows | the panel | sized for the line's longest row when the window opens, and kept. A row that outgrows it later is cut, whole in its tooltip |
| A tool's picture and its word | `LineToolSize()`, `DrawImageTextButtons()` | every tool's picture stands in a square as tall as the button's inside, the word starts right after it |
| Tools a picked row cannot use | `OrdersWindow` | greyed in place, Refit too. A depot order puts its choice where Unload is (across Full load, Unload and Wait on a ship or aircraft line) and leaves every other tool in place. Only a condition swaps the whole row |
| Two vehicle pictures close together | `LineDiagram` | a vehicle between stops joins a group at a stop beside it, so pictures are a whole row apart, with the count beside the picture in every lane |
| Height of a row and of a picture | `LineListRowHeight()`, `DiagramLayout` | a vehicle's picture is a third to a half of the row, so it reads as a mark beside the stops and not as a row of its own |

### Data

| Part | States | Input values | Source |
|---|---|---|---|
| A minute's colour | 3: runs, no vehicle, outside the hours | 2 flags | `LineUncoveredDepartures`, `LineWindowHolds` |
| A bar | 5: no record, 0, amount, amount with a cap, stayed in | amount, left behind, stayed in | `LineTaken` |
| The pick | 3: this departure, an end alone, none | minute or none, end | the panel |
| Page | 1 to 4 | opening, closing, the last departure, any typed time outside | `LineTimetable` |
| Vehicle's place | 2 x stops on each of 1, 2 or 4 lanes | slot and lane | its current order |
| Stop's row | a row | typed order index, or stop index in the half window | the first vehicle's orders |
| Ring's closing row | a row or none | the last typed station when it is the first again | the same |
| View | 2 | setting | `_settings_client.gui` |

### Height at 175%

Caption 21, header 64, Leave row 23, pager 34, board about 190, route row 23, 8 order rows of 19, tools 27: 543 in all,
as tall as the pictures. The list grows when dragged.

### Invariants

- No click on a toggle, a page, a departure or a row moves or resizes anything. Check: the widget boxes in the console
  print before and after each click.
- Every departure of the timetable is on exactly one page, and has a mark there in both views, its own or a "+12" it is
  counted in. Check: the console print counts marks over all pages against the timetable.
- The marks of one lane never overlap, so a click has one answer. Check: in the same print.
- Loop, Back and forth and Both ways move no name and no stop's mark. Check: the marks' places in the print.
- Every orange departure shows in orange, with a label or a tick. Check: print, and the picture of case 2.
- Text on the line's colour is black or white, as the badge picks. Check: pictures of a yellow and a dark blue line.
- A vehicle's own orders window draws as before. Check: the same shot before and after.
- The window is as wide as before, and as tall as the pictures. Check: 1069 x 548 at 175%.
- The board costs nothing between rebuilds: drawing walks the marks of one page. Check: frame rate window with the
  window open on the standing save.

### Skeleton

Both views, the pager and the diagram with plain rectangles and text, in the running game, on one line of each kind: a
2-ended tram line, a one-way loop each way round, a loop both ways, a typed line with clustered times, a line with a
depot and a waypoint between stops, a departure at the closing minute, a night line, a freight line on call, a line with
no vehicles, the half window, and an order deleted while paused. One shot each, checked against the cases, before any
polish.

## Decided while planning

- The day starts at the hour the line opens. It runs to the hour the line closes, one hour more when a departure leaves
  on that very minute (the closing minute still runs), and 24 hours when a typed time falls outside the service hours.
- It splits into `round(length / 6)` pages, 1 at least, of whole hours as even as they go, the longer ones last. A page
  fills the width whatever its length.
- The window opens on the page it is now, on the first when the line is shut, and stays on the page the player turned to.
- Names and marks stand in the same place on every shape of line (user, 2026-12-16: the space between them was not the
  same on a loop and a line there and back, and nothing may jump). Train and tram lines have plates, so their names
  start further on than a bus line's, as on the sheet of [line names](../design/line-names.md). So a ring no longer
  turns the way it does on the map, which put its return rule between the marks and the names on half of the loops.
- A round stop is white in a black outline, so it stands apart from the rule in any line colour (user, 2026-12-16: the
  circles were hard to tell from the line). An end is a little bigger, with its middle in the line's colour. A stop that
  does not serve the line is red, an end with a white middle, so it shows on a red line too.
- The mouse wheel turns the page over the board and the pager. It never zooms the map from there.
- A bar's height counts the people who wanted on: riders and left behind. The scale is the day's biggest over both ends
  and all pages, so pages compare.
- "Non-stop" in an order row shows only where it differs from the player's default for new orders. The `>>` column goes.
- A click on a departure picks it in every mode. With typed times the pick is also what Remove time removes.
- In the list, a click on a vehicle or on the room its count would take opens it, on a counted group the line's
  vehicles, on a stop's mark the station. With Ctrl it shows the place on the map. Anywhere else the row is picked.
