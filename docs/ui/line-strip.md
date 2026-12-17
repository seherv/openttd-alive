# Line strip (2026-11-13)

Since 2026-12-16 the strip is the line's diagram beside the order rows, with no names or scrollbar of its own
([line-board.md](line-board.md)). What a vehicle's place and a count mean stays as below.

Raised 2026-11-13 (user): the line window's one-row stop list cuts long lines short ("Soto del Burro North >
Cantacorneja del Campo Cotton Fields > Canta..."). Wanted: a sidebar on the right with a vertical line map of all
stops, scrollable for big lines. The window's layout is in [lines-and-orders.md](lines-and-orders.md).

## Common to every direction

- The strip runs down the right side of the window's timetable half, under the header row. The stops row goes, and the
  stops are edited in the order list below ([line-windows.md](line-windows.md)). A rule in the line colour joins one
  row per stop, with no blank rows between. End stops are rings,
  other stops dots, an unusable stop red. A loop's rule turns at the bottom and runs back up beside the stops to the
  first one, so it reads as a ring.
- Names cut with an ellipsis at the strip's width, the whole name in the tooltip. The strip has its own scrollbar.
- A click on a stop opens its station window, Ctrl+click jumps the main view, as in the vehicle lists.

## Directions (user picked 2 Live, 2026-11-13)

Built after the twin loops in [../design/two-way-loops.md](../design/two-way-loops.md), since the strip draws them:
on a both ways loop, the typed way's arrows run down the left of the rule and the other way's up the right.

- 1 Plain: the stops only.
- 2 Live (picked): plus each vehicle as a small arrow on the rule, left of it going down and right coming back, on
  the leg it drives or beside the stop it loads at. A click opens the vehicle, Ctrl+click jumps to it. Bunching and a
  stuck bus show at a glance, and the window gets back a sense of its vehicles, lost with the vehicle rows.
- 3 Stop health: plus yesterday's boardings per stop and a red mark where the status strip has a left behind or unused
  row.

## Look since 2026-12-16

The vehicles are drawn as themselves, not as arrows ([line-window-look.md](line-window-look.md) cases 8 to 12). The
placing rules below stay, and each "arrow" in them is now a vehicle's picture. One place shows one picture. Two or more
vehicles there show one picture and a count, and a red "!" or a red count marks one in trouble, whose picture it is.

## Data limits

- Legs are measured only from end to end (`leg_ticks`), so minutes per stop would need new measuring. Not offered.
- A stop keeps only its last boarding tick, so direction 3 needs a per-stop count. Direction 2 places a vehicle by its
  current order, mid-leg, with no new state.

## Built (2026-11-13)

- Direction 2 Live in `peep_line_gui.cpp` (`StripLayout`, `BuildStripGroups`). The strip is as wide as its lanes
  plus 10 normal font heights for names, the width a loop both ways leaves them (100 px at 1x), wider on other lines.
- An arrow sits between the stop it last visited and the next row its way, or beside the stop it loads at, so an empty
  run or a skip shows where it set off. A loop's closing leg rides the return rule at its middle, and on a one-way loop
  any jump back up the list rides there too.
- A vehicle in a line depot, or sent to any depot outside its orders, is not drawn.
- The ring draws the same whichever way the line turns on the map, since 2026-12-16: the stops' rule always stands next
  to the names. Only RTL text mirrors it.
- A click on a place with two or more vehicles opens the line's vehicle list, and the tooltip names each.
- The strip alone redraws every 250 ms, and only when an arrow moved. `peeps_line strip <line> click|scroll|name` drives
  it from the console, and `gui` prints its stops and arrows.
