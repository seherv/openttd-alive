# Loops both ways code

A loop line run both ways ([design/two-way-loops.md](design/two-way-loops.md)) in `jgrpp/src/peeps/peep_line.cpp`.
The one-way line rules are in [lines-code.md](lines-code.md). Read both before changing `Line::both_ways`.

## Orders

- `Line::both_ways` (saved, `LINE` chunk) is an option of `LineShape::Loop`. `MakesRows()` is true for it and for
  Back and forth, the two shapes whose line makes rows past the typed ones.
- The shared list is the typed rows (way 0), then the `way_back` rows the line makes (`OtherWayRows`): an
  Unconditionally jump to row 0, the first stop's copy, the other typed stations in reverse with their options and no
  waypoint or depot rows, and a jump to the first stop's copy. `AimOtherWayJumps` sets both targets after each
  `SetWayBack` and in `OnLineOrdersEdited`, which every order command runs after its edit, since an insert or delete
  shifts them and vehicles tick before the sync.
- A vehicle's way is the half its order index is in (`LineVehicleWay`): 1 past the typed rows. The jumps keep each
  vehicle in its half, so nothing else stores the way.
- Each way's end is its first stop (`LineEndOrder`): terminus 0 the first typed station row, terminus 1 the copy.
  `Termini()` is 2, `TerminusStation` gives the first stop for both, and `NextTerminus(t)` is `t` on a loop, `1 - t`
  on Back and forth. Legs, waits and depot drives are kept per way.
- The other way needs 3 stations: `SetLineRoute` refuses fewer (`STR_ERROR_LINE_BOTH_WAYS_STOPS`) and conditional
  orders (`STR_ERROR_LINE_BOTH_WAYS_CONDITIONAL`), and the order commands refuse a conditional insert.
- An edit that leaves 2 stations puts the other way to sleep: `both_ways` stays set, the sync makes no rows and joins
  every vehicle to way 0, and `RunsBothWays()` is false, so `Termini()` is 1 and every reader treats it as a one-way
  loop. The order window's checkbox stays ticked with `STR_ORDERS_LINE_BOTH_WAYS_ASLEEP_TOOLTIP`. A sync that finds a
  third station again wakes it: it makes the rows, splits the fleet (`SplitWays`) and refills the timetables.
- A vehicle on way 1 refuses typed order and timetable edits (`STR_ERROR_LINE_OTHER_WAY`, `LineEditFromOtherWay`)
  while way 0 has a vehicle. A lone way-1 vehicle edits, since no way-0 window is left to edit from.
- Reverse keeps each vehicle on the leg it drives, so a bus keeps its map direction and changes way
  ([lines-code.md](lines-code.md) Leg places).

## Ways

- Turning it on keeps each vehicle on its leg, so one on the way back of Back and forth runs way 1, then splits the
  fleet (`SplitWays`) to floor(n/2) on way 1, moving from either way: first those in a depot or bound for their way's
  first stop, then by the call they head to. A move keeps the stop a vehicle heads to (`SwitchVehicleWay`: call k of
  n maps to call (n - k) mod n). Turning it off moves every vehicle to way 0 (`JoinWays`). Back and forth keeps each
  on its leg, way 1 on the way back.
- A joining vehicle takes the way with fewer vehicles, way 0 on a tie.
- The only other change, balancing: a vehicle claiming at end t moves to end 1 - t when way 1 - t has none and way
  t has 2 or more (`LineClaimDeparture`), and only onto an end row for the same stop that holds schedule 1 - t, which
  an edit before the sync can break. The move inside `UpdateVehicleTimetable` keeps `cur_timetable_order_index`
  (`MoveVehicleRow` with `timing`), since the hook goes on to time that row. The hook then claims on the schedule the
  claim returns (`LineClaim::schedule`) and runs the first-row arrival rules for the row the vehicle arrived at.
- A move sets the vehicle's order indices directly, never through `CmdSkipToOrder`, and clears its hold and depot
  plan (`ForgetWay`). `SignUpMoved` signs up again only those in a depot or loading at an end.

## Timetables

- Each way is its own loop under its end: Times keeps a list per way, mirrored by default when turned on, and Fleet
  and Headway fill both. Fleet spaces each way by its own vehicles (`LineWayFleets`), counting the one that balancing
  will move into an empty way. Needs N counts each way on its own vehicles, and a loop makes no empty runs.

## Way names

- `LineWayNameOf(line, way)` returns `{turn, via}` for the GUI: via is the first stop after the end on that way
  (`stops[1]` for way 0, the last stop for way 1), and `turn` is Clockwise, Anticlockwise or None.
- `LoopTurn` winds the straight legs between the stops around sample points over their tile box (up to about 128 per
  side) and names a turn when one sign holds 3/4 of the inside. Screen y runs down and the screen mirrors the tile
  frame, so a positive winding in tile coordinates reads anticlockwise. `LineTurnOf` caches it by the stops'
  sign tiles in `turn_tiles`, never saved, for any loop of 3 stops or more.

## GUI

- `LineShownRowsOf(v)` (`peep_line_gui.cpp`) gives the rows a vehicle's windows show: way 0 the typed rows, way 1
  a divider (`LineMadeRowsText`) over its own rows in grey, jumps hidden. A lone way-1 vehicle also sees the typed
  rows, since it edits them. The orders window maps selection, scrolling, drop targets (typed rows only) and Skip to
  through it, and deselects an order that leaves the shown rows.
- The orders window's caption names the way after the vehicle (`CaptionText`, `LineWayText`), the whole name in its
  tooltip. The caption is sized without the way, so a long name is cut and the window never widens or reinits.
- The orders window's line row ends in a Both ways checkbox (`WWT_BOOLBTN` plus its label, either click toggles)
  that posts `SetLineRoute`. Nothing in the row changes size with the shape, so no control moves on a click. It
  greys out with its own tooltip on Back and forth, and on a loop the engine would refuse (`LineBothWaysRefusal`:
  conditional orders, under 3 stops). The label is never disabled, since a disabled `WWT_TEXT` draws the checker in an
  invalid colour, so its text turns grey and its click checks the box.
- Every place that shows a player an order number counts the shown rows from 1, hidden jumps uncounted
  (`LineShownRows::NumberOf`, `LineOrderNumber`): the orders and timetable lists, the vehicle status bar, the cargo
  type orders caption, the map's route steps, scheduled dispatch's assigned order and the autoreplace refit news. A
  way-1 window numbers its own rows from 1, a lone way-1 vehicle its typed rows then its own. The order export window
  keeps raw numbers, and so do conditional jump targets, which match since only a plain loop keeps conditionals.
- The JGR timetable window (`ShownRows` in `timetable_gui.cpp`) keeps row 2k for each shown order and its travel row.
  After a way's last stop that is the row into the jump's target (2m-1, 2n-1 for order 0), which times the leg, and
  its departure time is the last stop's.
- Whether a way-1 window shows the typed rows depends on the other vehicles, so the orders window compares its rows
  each game tick (`OnGameTick`) and refreshes when another vehicle's move changed them.
- The line window's times head is two lines on both ways: the end stop, then each way's column head
  (`LineWayHeadText`: Clockwise, Anticlockwise, or "via X" with no turn), the whole name in its tooltip.
- Status rows name the way instead of the end stop (`LineEndName`). `LineOtherWayRefusal` names both ways in
  `STR_ERROR_LINE_OTHER_WAY`.
- Test: `peeps_line ordrows` and `ttrows` print the shown rows and press rows or buttons. A button's new state shows
  only in a later step's print, since the window updates on its next redraw.
