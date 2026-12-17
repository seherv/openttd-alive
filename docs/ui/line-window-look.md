# Line window look (2026-12-16)

Raised by the user: the one-window layout ([line-windows.md](line-windows.md)) is better but reads as a flat wall of
text, "a bunch of text and 0 icons". Wanted: more interface elements and a clearer hierarchy.

Picked 2026-12-16 (user): direction 1, built the same day. Direction 2 goes on as pictures, since its scrolling is
annoying. Direction 3 becomes a view the player switches to, unless 2 and 3 can be joined in one.

`tools/mockups/line_window.py` draws the three directions 984 px wide from a clean map shot. Each picture holds one line twice: 2 trams of the 10 it needs, and all 10.

## In all three

- The line's badge, a picture of its vehicle and the count open the window, with picture buttons to buy, replace and
  rename beside them.
- Each problem starts with a picture of its kind and keeps its fix button.
- Orange means a departure no vehicle will run. The line's colour marks everything that belongs to the line.
- Order tools carry a picture and one or two words. Their tooltips stay as they are.
- A stop drops the town's name when every stop on the line shares it, so names stop being cut to the same few letters.
- A row says only what differs from normal, so "Go non-stop to" becomes a small arrows picture and "waits 2 min" stays.

## Directions

1. Icons: every part stays where it is now. The times get a header in the line's colour and the trams drawn on the
   strip are our own.
2. Station board: the timetable is a dark board across the whole window, a column an hour with the minutes under it
   and the riders small beside each. The strip and the order list become one diagram of the line, with its trams on
   it, beside the tools.
3. Day chart: the same line diagram and tools as the station board. Above them the day is drawn as bars, one for
   each departure and as tall as its riders yesterday. A hollow orange box is a departure with no vehicle, and an
   orange cap shows the people left behind.

Directions 2 and 3 add a fleet meter: one box a vehicle the timetable needs, filled for each one the line has.

## What each costs

- 1 is the smallest build and stays the most text of the three. Only a part of the day shows without scrolling.
- 2 fits the whole day up to a departure every 20 minutes with two ends. Every 10 minutes it needs to scroll.
- 3 fits the whole day at any pace. From a departure every 10 minutes the bars get too thin for their numbers, which
  then show under the mouse.
- 2 and 3 merge the strip into the order list. A loop line run both ways (docs/lines-both-ways.md) has a second list
  of rows. None of the three pictures shows such a line, so its diagram still has to be drawn.

## The board and the chart joined (first pictures, too crowded)

`tools/mockups/line_day.py` draws it. It replaces directions 2 and 3, and the day never scrolls. The user found it
kinda crowded and asked for pages side by side (2026-12-16), so the next section thins it out.

- A column an hour across the window, from the line's first hour to its last. A night line starts at 22 and runs past
  midnight. The hour it is now is lit, with a thin line at the minute.
- Each end has a lane of fixed height: its name as a sign in the line's colour, a bar for each departure, and the
  minutes under the bars. A loop with one end gives that end the whole height.
- A bar is as tall as its riders yesterday. An orange cap is the people left behind, a hollow orange box a departure
  with no vehicle.
- Hours in a row with the same minutes share one text under a bracket, "10 30 50 past every hour". From 5 departures
  an hour it reads "every 5 min", or "5 trips" when the gaps differ. This is what lets the board fit at any pace.
- Riders are written over the bars while the bars are 10 px wide or more. Thinner bars get a number only on the peaks.
- The bar nearest the pointer gives its time and riders. A click picks it, and they stay written at the lane's right.
- The strip and the order list become one diagram. A loop has a second rule back from the last stop to the first, and
  a line run both ways has vehicles on both sides of each rule.

Still open in it: the other way's rows when both ways differ, and what a freight line on call shows in the board's
place. The picture has only a text there.

## The board in pages (picked 2026-12-16)

The user picked 1 as the default and 2 as a second view the player toggles. The design in force is
[line-board.md](line-board.md), which holds the cases and joins of the times and of the diagram.

`tools/mockups/line_pages.py` draws the picked boards at the built window's true width, and the first one on a loop run
both ways and on times set by hand.

- In 1 and 2 a page is 6 hours, counted from the line's first hour, so a day has 2 to 4 pages. The window opens on the
  page of the hour it is now.
- The pager is the whole day drawn small, a button a page with an arrow at each side. Missing vehicles and people left
  behind show on it in orange, so trouble on another page is seen without turning to it.
- 1, bars: each departure has its own minute under its bar and its riders over it. Below 28 px a departure (closer than
  every 10 minutes) only the quarters get a minute, and only peaks a number.
- 2, station timetable: a row an hour, a half of the window an end, riders small beside each minute. Every 5 minutes
  leaves no room for riders, except where people were left behind.
- 3, whole day: no pages. Not picked.

All drop the fleet boxes for "needs 10", move the order tools to one row at the bottom, and let the line's
diagram take the full width.

## Blueprint (direction 1, 2026-12-16)

The window's parts, modes and joins stay those of
[line-windows.md](line-windows.md). This adds how they look.

### Cases

| # | Where | State | Shows |
|---|---|---|---|
| 1 | Header | line with vehicles | badge, the first vehicle's picture and the count as one button, "needs 10" orange when short |
| 2 | Header | no vehicles | the toolbar's vehicle list picture of the line's type, and the count |
| 3 | Header | another company's line, no stops, no vehicles | greyed as today: all three, buy alone, replace alone |
| 3b | Header | the timetable changes tomorrow | "Timetable changes run from tomorrow" in the needs text's place, as today |
| 4 | Problems | none, 1 to 3, more than 3 | green square and text, or a picture of the kind, the text, its button |
| 9 | Diagram | two or more at a place | a vehicle in trouble, else the first one, and the count. A click opens the line's vehicle list, the tooltip names each |
| 10 | Diagram | a stopped, broken down or lost vehicle | a red "!" in the count's place, or the count in red and that vehicle's picture |
| 11 | Diagram | train, articulated road vehicle, ship, plane | the front with its articulated parts. A ship or plane is shrunk by halves until it fits the lane, the rest is cut |
| 11b | Diagram | a set with an empty picture | today's arrow |
| 13 | Order rows | station order | number, non-stop arrows, the stop's name, what differs from normal with a picture, "end" |
| 13b | Order rows | a station order that stops on the way | no arrows |
| 13c | Order rows | a wait at an end, an order colour, a plane out of range | the wait and "end" both, the colour on the name, the warning last |
| 13d | Order rows | a long name and several extras | the name column takes up to half the row, then each text is cut at its column |
| 14 | Order rows | a stop the line only passes | "via" and the name, with arrows when it is non-stop |
| 15 | Order rows | depot, waypoint, conditional and the rest | the full text as a vehicle's own orders window writes it |
| 16 | Order rows | made rows (way back, other way) | as 13 in grey, under the divider |
| 17 | Order rows | a stop the vehicles cannot use | the name in red and why |
| 18 | Tools | station order | Go to, Delete, Non-stop, Full load, Unload, Wait, Refit, Manage, all with a picture |
| 19 | Tools | depot, waypoint, slot, counter, label, none | the middle of the row turns to that order's tools |
| 19b | Tools | conditional, with every variable | up to five boxes share the middle and cut their text. The order's row spells the condition out |
| 20 | Tools | ship or plane line | as 18 and 19 with no Non-stop |
| 21 | Names | every stop in one town | the town's name left off in the board, diagram, order rows and problems |
| 22 | Names | stops of two towns, a stop named like its town, "Soto" beside "Sotogrande", two stops left with one name | the full name |
| 23 | All | 100%, 175% and 200% scale | one row height for the orders and the half window's stops. Small pictures draw at 1x where 2x would not fit it, and buttons grow with theirs |

Left out: right-to-left text mirrors by the same rules as today and gets one look, not a row for each case.

### Parts

1. Icon set: `media/baseset/line_icons.grf`, made by `tools/lineicons/line_icons.py`, `SPR_LINE_ICONS_BASE` on.
2. Buttons with a picture: the dropdown widgets in `src/widget.cpp` draw `WidgetData::sprite` before their text, as
   `WWT_PUSHIMGTEXTBTN` already does.
3. Line window trees: two of their own in `order_gui.cpp` (ground, and ship and plane), with the panel, Route row,
   order list and one tool row. The vehicle's own windows lose the line planes they never show. Code that updates a
   widget one kind of tree lacks asks `Mode()` first, and planes, pressed state and tooltips go through helpers that
   skip a missing widget.
4. Order row drawing: `DrawLineOrderRow` beside `DrawOrderString`, for station orders of a line window alone.
5. Panel drawing in `peep_line_gui.cpp`: header and problem pictures. The rest is in [line-board.md](line-board.md).
6. Stop names: `LineStopNames`, the one place that leaves the town off, the ways' names included. Tooltips, window
   titles and a vehicle's own windows keep the full name.
7. Vehicle pictures: one function that draws a vehicle's front and its articulated parts into a box, facing left or
   right, and says whether it drew anything.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Widget ids shared by two kinds of tree | part 3 | the mode says which tree it is, and the helpers skip what that tree lacks |
| The condition tools in four trees | part 3 | one function makes the row for each tree, the slot, counter and label rows too |
| Tool row width over its planes | the stack widget | it takes the widest plane, the station tools. A conditional box in a line window has one small fixed width, so five of them stay narrower |
| Picture and text of a button | `LineToolSize` | it sets room for the picture, the gap and the widest text. The drawing gives the text that room first |
| Height of every row of buttons | `LineToolHeight()` | one height, read by every row |
| Ground of the lists, board and problems | `DrawLineWell` | one shade, darker than the buttons |
| Muted text | `LINE_MUTED_TEXT` | row numbers, made rows, hints and times outside the hours, readable on that ground |
| Orange times and the "have no vehicle" problem | `LineUncoveredDepartures` | one call a rebuild, both read its answer |
| A problem and its picture | `LineProblem::picture` | set where the row is made, so no row is without one |
| Place of a message's text | `MessagePictureWidth()` | picture and text boxes both read it, so the texts line up under each other |
| Row height of the orders and the half window's stops | `LineListRowHeight()` | one function, so the diagram lays out alike on both |
| A wait in an order row | the row's extras | the far column says only "end" and the like |
| Where extras start in an order row | `DrawLineOrderRow` | two fifths of the row, so they line up whatever the names |
| Size of a vehicle picture | `DrawVehiclePicture` | never under 1x for a road vehicle or a train, so the line and its header show the same tram |

### Data

| Part | States | Input values | Source |
|---|---|---|---|
| Problem picture | 11 | `SpriteID` | the maker of each row, see Pictures |
| Mark of a place in the diagram | 4 (none, "!", count, red count) | vehicles at the place x any in trouble | `LineDiagram` |
| Station order's way of going | 4 | the order's non-stop type | arrows or none, "via" or none |
| Vehicle picture | 4 types x 2 ways | front vehicle x lane | `GetImage(direction)` |
| Station order extras | unload 5, load 5, refit 3, wait 2, road side 5, platform end 4 | the order's fields | `Order` |
| Stop name | 2 (short, full) | same town x starts with its name x something left over | `Station::town`, the name's text |

### Pictures

| Row or button | Picture |
|---|---|
| No stop for the vehicles, no way between two stops, a lost vehicle | the stock warning sign |
| No vehicles, departures with no vehicle | the line's vehicle with a plus |
| People left behind, a stop nobody uses | the passengers' cargo picture |
| Cargo piling up, too little cargo | that cargo's own picture |
| Left late | the clock with a red rim |
| Vehicles too old, Replace | the stock autoreplace picture of the type |
| Go to, Delete, Manage, Rename | the stock orders arrow, bin, pages and pencil |

A problem that stops the line altogether comes first and shows its text in white, the rest in black.

### Skeleton

Both line trees and both vehicle trees with words only. Open a tram line, a ship line, a line vehicle's own orders and
a plain vehicle's, then run the width check over every order type and every conditional variable.

### Invariants

- No click on a tool, a row or a toggle resizes the window or moves another widget. Check: the width in the
  `stops,line` print of the line window, over every order type and every conditional variable.
- A vehicle's own orders window draws as before. Check: the same shot before and after.
- Every picture button has a tooltip. Check: the widget tree has no picture button without one.
- The window is as wide at 175% as before the pictures: 1069 px for a line in one town (it was 1058 to 1070). Full
  station names and freight lines need more, up to 1450 px (1411 before).
- No text is cut on a button, and no picture is taller than its button, at 100%, 175% or 200%.
- An order row with more to say than fits ends in "...", and what is wrong with the stop comes first.
