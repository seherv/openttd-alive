# Lines code

Lines and timetables step 1 in `jgrpp/src/peeps/`: the line object, its orders and groups, the windows and the `LINE`
chunk. The design is [design/timetables-and-routes.md](design/timetables-and-routes.md), the clock
[design/one-clock.md](design/one-clock.md). Read this before changing `peep_line*` or the hooks below.
Which vehicle takes which departure and depot idling are in [lines-departures.md](lines-departures.md). The plans by
kind of day, their periods and files, needs N and leg times are in [lines-timetable.md](lines-timetable.md).

## Files

- `peep_line.h`: `Line` (a pool, up to 64000), `LineVehicle`, `LinePlan`, the tuning constants and the engine hooks.
- `peep_line.cpp`: assignment, idling, `OnTick_Lines`, the order sync and the commands (`peep_line_cmd.h`).
- `peep_line_console.cpp`: `peeps_line`, the hidden test command over those commands (docs/test-commands.md).
- `sl/peep_line_sl.cpp`: the `LINE` chunk ([peeps-save.md](peeps-save.md)).
- `peep_line_name.cpp`: a line's letters, number, colour and name, and every text made from them
  ([design/line-names.md](design/line-names.md)).
- `peep_line_badge.cpp`: how a badge looks and how wide it is, and the badges beside station signs (`SignBadges`).
- `peep_line_gui.cpp` with `widgets/peep_line_widget.h`: the line window (`LineView`, one per line), the route drawing
  on the map, and `LineVehicleListState` for the group vehicle list.
- `peep_line_list_gui.cpp`: the Lines list (`WindowClass::LineList`, one per company and type), with its towns, find
  box and short filter. The group window's Lines button opens it.
- `peep_line_rename_gui.cpp`: the rename window (`WindowClass::LineRename`), opened from the line window and the group
  window.
- `peep_line_day.cpp`: `LineBoard`, the day in pages the line window draws as bars or as a station timetable, and the
  hours' grounds in the company's colour (`LinePeriodColour`).
- `peep_line_field.cpp`: the steps, text and typed values of the window's frequency and clock fields.
- `peep_line_messages.cpp`: `LineMessages`, the three rows at the window's foot with their fix buttons.
- `peep_line_shift.cpp`: `LineShiftMisses`, the messages for shifts no run gets workers to or home from, one for each
  plan that lacks the run, and the hours their Set hours button sets ([design/shift-rides.md](design/shift-rides.md)).
- `peep_line_diagram.cpp`: `LineDiagram`, the line with its stops and vehicles at the left of the order rows.
- `peep_line_board.cpp`: the stop board, `ApplyLineDepartures` called from `departures_gui.cpp` after
  `MakeDepartureList`.

## Rules a new code path keeps

- A line owns one group. A name the player gave it and its colour are the group's, the colour set as the group livery's
  second colour, and autoreplace by group keeps the line. Deleting the group deletes the line (`OnLineGroupDeleted`).
  `Line::group` is set once, by the constructor, and `LineOfGroup` reads an index by group that a line's constructor or
  destructor marks for a rebuild.
- Membership is the group: a vehicle that leaves the group drops off when the group command flushes
  (`OnLineVehiclesLeftGroup`, paused or not), a deleted one at once (`OnLineVehicleDeleted`), so a vehicle taking its
  index starts with no record. The tick's `PurgeLineVehicles` catches any other path.
- Each member holds its number on the line (`LineVehicle::number`), which its name shows
  ([ui/line-vehicle-names.md](ui/line-vehicle-names.md)). Every join goes through `AddLineVehicle`, which hands out the
  lowest free number, and `OnLineVehicleReplaced` carries it to the renewed vehicle. `ShownLineNumber` feeds the name
  formatter, the vehicle list and its number sort.
  One the line stopped in a depot is started as it drops off, leaves or its line is deleted (`ReleaseVehicle`), and one
  waiting at an end loads and leaves as its row says. A vehicle taking itself off keeps a copy of the line's orders.
- Any group move into a line's group joins the line (`JoinLineByGroup` from `CmdAddVehicleGroup`), so a drag in the
  group window or any clone of a member, shared or copied, joins once refitted. `AddVehicleToGroup` is `CMD_NO_TEST`, as
  `LineVehicle` is. A line with under two stops refuses the move.
- The shared order list of the line's vehicles is the master ([ui/lines-and-orders.md](ui/lines-and-orders.md)).
  `MakeLine` turns a vehicle's list into a loop line with an unnamed group, named by the rules, and every sharer
  joins. It refuses fewer than 2 stations, a sharer already on a line and a vehicle its company does not own.
- The list is typed rows, then on back and forth or a loop both ways ([lines-both-ways.md](lines-both-ways.md))
  `way_back` generated rows (`LineTypedOrders`). The way back is the typed station orders between the first and last
  station orders, reversed with their options, with no waypoint or depot orders, since a waypoint typed for the way out
  sits on the outbound track of a double line. `stops` is the typed station orders, and doubles as an empty line's copy.
- The order commands (`order_cmd.cpp`) find a list's line by `LineOfOrders`, which walks the shared list for a member.
  They act on typed rows only, refuse the way back with `STR_ERROR_LINE_WAY_BACK_ROW`, and an append goes after the
  typed rows. The vehicle list's change orders skips the way back. Back and forth and Both ways refuse conditionals, a
  bulk edit and append reversed. Each execute calls `OnLineOrdersEdited` after its edit (a bulk edit through a scope
  guard), which sets `orders_stale`, re-aims the jumps and gives the end rows their dispatch schedules at once
  (`SyncEnds`), since vehicles tick before the sync.
- `SyncEnds` compares each end's stop and each loading vehicle's end before the edit (`RecordEnds`) with after. A
  hold goes only when its end's stop moved, its vehicle stood loading at that end and no longer does, or on a loop both
  ways it runs the other way, since a vehicle holds its departure on the whole run there. A vehicle loading at an end
  the edit made or moved signs up there (`LoadingEnd`: its row still names the stop it stands at). A vehicle leaving
  its end empty gets its no-load back after an edit to its row, and stays on the line (`KeepOnLine`) once its stop is
  no end. The hook settles the list of the vehicle edited, not the line's first member's.
- A command that edits more than once (Reverse, Insert orders from vehicle, a bulk edit) holds a `LineEditBatch`, so
  the line settles once, at its end, against the list before its first edit. A sync inside the batch settles it and
  records the list again.
- A line that makes rows takes typed rows only while twice them plus the 2 jumps fit `MAX_VEH_ORDER_ID`
  (`LineRowsFit`). A sync that still finds no room runs the loop one way.
- The timetable command (`CheckLineTimetableEdit`) refuses the way back, schedule assignment and an end order's wait,
  which the line sets (`STR_ERROR_LINE_SETS_DEPARTURES`). A wait, fixed wait or leave type edit marks the line stale,
  since the way back copies them.
- `OnTick_Lines` runs `SyncLineOrders` on a stale line as its owner: it shares the list with every member, drops typed
  dummy and implicit rows, rewrites the way back as a diff against the old one (`SetWayBack`), re-derives `stops` and
  the end orders (`AssignEndSchedules`), clears the legs, signs the vehicles up again and refreshes the generated
  timetable. State changes only there and in commands.
- `SetWayBack` keeps a made row that is still the same call and gives it the typed row's new options in place
  (`UpdateRow`, which carries them to a vehicle bound for it or loading there, as the order and timetable commands do).
  Only a call added or dropped inserts or deletes a row, so an option edit never skips a vehicle past its stop or ends
  its loading. The diff weighs a row a vehicle is on above all others, so it keeps that row when a call moves. Only a
  list too long for the diff table matches its ends one by one first.
- Line code and autoreplace edit inside a `LineEditScope`, where `LineOfOrders` returns nothing, so their own edits pass
  the order command hooks. Windows read `LineOfSharedOrders`, which ignores the scope, since a scoped edit can redraw
  them. Line vehicles make no implicit orders.
- Ends by order index (`LineEndOrder`): a loop's is its first station order, a back-and-forth line's its first and last
  typed station orders. A vehicle that skips an end order misses that departure.
- Sharing: `CO_SHARE` from a member joins (`JoinLineBySharing`), a copy does not, and Stop sharing or deleting the
  whole list leaves with a copy of the orders (`LeaveLineForOrders`). A vehicle joining an empty line gets orders
  written from `stops` and `shape` (`WriteStopsAsOrders`), the one path that writes orders from the stops.
  `InRangeOfStops` refuses a shape change or join that puts a leg past a member plane's range. `LineVehicle` is
  `CMD_NO_TEST`, since an execute failure would trip the test check.
- A removed station, waypoint or depot turns its orders into dummy rows, and `RemoveVehicleOrdersIf` calls
  `OnVehicleOrdersDummied`, which sets `orders_stale`, so the next sync drops them. `OnLineStationRemoved` (station
  destructor) also drops the station from an empty line's `stops`. Fewer than 2 stops sends every vehicle to wait in a
  depot.
- `SetLineRoute` changes the shape at once through `SyncLineOrders`. On back and forth, each sync first drops a last
  station order back at the first stop (a b c a), then the typed calls that retrace the way out (a b c b), keeping
  depots and other rows where they are, and the line makes the way back. A repeating list (a b a b) has no turn and
  stays.
- Leg places: a command that rebuilds the made rows keeps each vehicle on the leg it drives. `LinePlaces` reads each
  vehicle as the stops of its way from the one it is bound for round to the one it left, plus its waypoint or depot
  row. After the rebuild `RestoreLinePlaces` puts it on the call, on either way, where the stop it left precedes the
  one it is bound for and most stops round them match, then on its waypoint or depot row on that leg. A lost leg
  falls back to its stop followed by the next, then its stop, then the stop after the one it left. Reverse
  (`StripLineWayBack`, `RestoreLineWays`) and `SetLineRoute` use it, so a bus keeps its map direction. The snapshot
  (`LineLegs`) also holds whether the line ran both ways before the strip, so the sync still sleeps or wakes it when
  an unsynced edit in the same tick changed its stop count. Insert orders from vehicle puts the copies after the
  typed rows through `InsertOrder`, which shifts the vehicles past them, so it rebuilds nothing.
- Determinism: state changes only in commands and `OnTick_Lines`, which walks lines in pool order and vehicles sorted
  by index and feeds `UpdateStateChecksum` with each vehicle's hold and idle state. Nothing reads client settings.

## Windows

- The windows only read lines and post commands. Edits are disabled unless the line's owner is the local company.
- Game code calls `InvalidateLineWindows`, which defers to the next redraw (`gui_scope` false), so it is safe from a
  command or the tick. A deleted line's window closes at once (`CloseLineWindows`), since a new line can take its id in
  the same game loop. The list keeps line ids, never pointers.
- `SCC_GROUP_NAME` and `SCC_VEHICLE_NAME` ask the line for its name, so the group window and the vehicle names match the
  line window. A group holds a name only when the player typed one.
- A new way to change a line's code or name calls `InvalidateGroupNameWindows`, which sorts the lists again, and
  `InvalidateLineWindows`, which marks `SignBadges` old. An order edit marks it old from `order_cmd.cpp`.
- Map drawing: only lines with an open line window draw, each leg as a straight line between stops in the line colour
  over black, a broken leg dashed red over it. A leg is broken when its end stop has no stop for the line's vehicles,
  or a member heading along it has `PathfinderLost`. `ViewportPrepareLineRoutes` (gfx.cpp) marks old and new legs
  dirty, `ViewportDrawLineRoutes` draws at the end of the viewport pass. Drawing reads no client-only state into the
  game. `InitializeGame` drops the kept legs (`ClearLineMapRoutes`), since their tiles can lie outside the next
  map, the title game's included.
- Leaving a line: `PurgeLineVehicles` gives a vehicle that left the group while others stay a copy of the orders,
  off the line's dispatch, whichever command moved it. Vehicles that left together keep the shared list. It runs from
  `GroupChangeDeferredUpdates::Flush`, after the group loops, since the copy changes the shared lists they walk.
- Messages (`BuildLineStatus` in `peep_line_messages.cpp`): rows built from the line each redraw, news first, then the
  severe ones, then by riders lost. Three show, the rest scroll. A row about a plan other than the tab's names its day.
  Each fix posts a command or opens a window, never changes the game itself. The fix buttons share one width, sized to
  the labels of the rows shown, and a cut row shows its whole text as a tooltip. Coverage buys at the depot nearest the
  terminus within 64 tiles, else opens the depot build tool, and rechecks the depot on the click.
  The depot and the tool take a member's track or road type, else the line's `rail_type` or `road_type`: the last
  built track when the line was made, then each joining vehicle's type. An empty line matches road or tram only,
  since a motorway type powers no depot's road. A line made in the list stores no road type, as the list cannot tell
  trams from buses.
  Riders count only passengers, so a mail line counts none and shows no demand or unused stop row. Removing a stop
  deletes the typed order that calls there (`RemoveLineStop`), found by station in the current orders, since `stops`
  is stale until the sync.
- Day board and diagram, with their cases, joins and invariants: [ui/line-board.md](ui/line-board.md). The board is
  built anew for each paint, click and tooltip from the line, the tab, the pick and the page, so none can disagree.
  `gui.line_timetable_view` picks the view for every line window, and it is a client setting, so it changes no game.
  The diagram lays itself out on a `LineListView`, the list's box, scroll and row height, which the order list and the
  half window's stop list both fill in.
- Look of the line window ([ui/line-window-look.md](ui/line-window-look.md)), and the order of its parts with the rules
  of tabs, fields, hours and messages ([ui/line-period-window.md](ui/line-period-window.md)): `LineStopNames` is the one place that
  leaves a shared town name off. `DrawVehiclePicture` draws a vehicle's front with its articulated parts. Icons are
  `SPR_LINE_ICONS_BASE` on, from `tools/lineicons/line_icons.py`. Order rows: `DrawLineOrderRow` in `order_gui.cpp`.
  Button rows take their height and width from `LineToolHeight` and `LineToolSize`.
- The supply and piling rows for freight and their Set times fix (`FitLineDepartures`) are in
  [line-supply.md](line-supply.md).
- Buy for a line: `ShowBuildVehicleWindowForLine` tags the buy window with the line, and `OnLineVehicleBuilt`, from
  the buy callback on the buying client, posts `LineVehicle` to join. `CloseLineWindows` clears the tag
  (`ForgetLineBuyWindows`), since a new line can take the old id.
- A vehicle that joins stopped, one bought for the line included, stays stopped holding nothing, so the player can
  refit it. Its owner's start in a depot signs it up for the next free departure (`OnLineVehicleStarted`), and one
  started out on its run carries on to its next terminus.
- Replace fleet, the model a retired one goes to and the depot a train picks to swap in are in
  [line-replace.md](line-replace.md).
- A chain with no cargo room, a loco bought for the line, waits in its depot holding nothing until it gets wagons.
- Stop board: `ApplyLineDepartures` swaps JGR's per-vehicle rows for a line's vehicles at a station for the line's own
  covered runs from `LineRunCalls`, with waiting time 0 so the status reads on time or delayed. Display only.
- A line has one window, the timetable half over the order editor: an `OrdersWindow` in `OrdersMode::Line`
  (`LineStops`) holding a `LinePanel`. With no member that can edit, or on another company's line, it is the half
  alone: `LineWindow` (`LineView`), a frame around the same panel. Both are numbered by the line. Decisions, cases and
  which part owns what: [ui/line-windows.md](ui/line-windows.md).
- `ShowLineWindow(line)` is the one way in. It raises the window the line should show, or opens it in the other kind's
  place (`TakeWindowPlace`) and closes that one, so a line never has both open.
- `LinePanel`: widget ids from `WID_LP_BEGIN` up belong to it, and the host passes it every event first, the mouse up
  and Escape of a drag over the hours included. Its parts stand above and below the order rows, each of one height in
  every tab, mode and view, and the list between them takes all the spare height.
- Order half: it edits the line's shared list through one member (`LineWindowMember`: the one it holds while it may
  edit, else the first that may). Order events reach it through `InvalidateLineStopsOrders`, since its number is the
  line. It must never hold a freed vehicle, since input and timers reach a window between a vehicle's deletion and the
  GUI pass. So `OnLineStopsVehicleDeleted` moves it to another member in command scope, or turns it to the timetable
  half when none is left. A member that leaves the line moves it the same way, and a replaced one hands it to its
  replacement. A train's front engine moved off the front or sold from it (`OnLineFrontEngineGone` in
  `CmdMoveRailVehicle` and `CmdSellRailWagon`) hands the window and its line record to the engine that takes its
  orders, or leaves the line at once when none does.
- A line bus's orders window (`OrdersMode::LineBus`) and timetable only read: the banner, Edit stops (opens the line's
  window), Leave line, Skip, and Expected in the timetable. Each GUI-scope refresh runs `FollowMode`, which on a change
  of mode (Make line, Leave line) closes the old mode's children and relayouts. `CheckLineDispatchEdit` refuses every
  scheduled dispatch command on a line's list, since the line writes its schedules. `CmdBulkOrder` (an order list
  import) honours it too. On a line's list `ClearSchedules` keeps the schedules and `SelectSchedule` selects none, so
  the slot ops after it do nothing. Deleting the line's group runs in a `LineEditScope`, so freeing the vehicles
  passes the check.
- Orders rows: on a back-and-forth line the list rows are the typed orders, a divider that is no order, the way
  back, then End of Orders. Clicks, drags, scrolling and drawing go through `RowOfOrder` and `OrderOfRow`. A drop
  ends only on a typed row, or past the list end when there is no way back. A selected way-back row disables every
  edit widget and hotkey but Skip and close. The competitor orders window has no line row.
- Line changes refresh the orders and vehicle windows through `InvalidateLineButtons` with `VIWD_MODIFY_ORDERS`,
  since the orders window reads other data values as an order move.
- Leave list: as riders need (0) or at typed times (1), and on a freight line also the headways, which
  `SetLineTimetable` keeps at 5 minutes or more. Picking typed times brings back the kept `lists`, and posts with copy
  when an end in use has none, so a first switch, or one after a loop became back and forth, starts from the times shown.
  A drag over hours or in a field shows its own value until the release, which posts the one command.
- A line vehicle's state words (`LineVehicleListState`) show in the game's vehicle list when it lists that vehicle's
  group (`DrawVehicleListItems`), in the name line. The group window repaints a line's list each second, since no
  vehicle event marks a state change, and the count button opens it ungrouped (`ShowLineGroupVehicles`), since a
  shared-orders row has no state. The line window has no vehicle rows.
- Window words take the line's noun (`LineNounOf`): its members' type, else tram by `road_type`, else truck when the
  first stop has only truck stops, else bus.
- `peeps_line gui <line>`, `peeps_line list <company> <type>` and `peeps_line ordwin <vehicle>` open the windows and
  print each control's centre, for driving the GUI by xdotool (docs/test-command-gotchas.md). `peeps_line stops`,
  `ordrows` and `ttrows` open the line's or a bus's windows, press a button and print the rows and each button's state.

## Save

- `LINE` is one RIFF record written through a byte buffer, so its length is set before writing. Each line: index,
  group, shape, rail and road type, `orders_stale`, stops, its name's parts, `way_back`, the three plans with their runs
  and marks, `made_for`, `today` and `yesterday` with their counts, the kinds of the days ahead, `early`, the rider
  records, `kept_runs`, legs and stop times, each terminus's depot drive, each leg's last 3 track waits, vehicles and the
  departures taken in the last two days. Load rejects every enum, minute, frequency and terminus out of range, runs out
  of order, vehicles out of order, and a vehicle number of 0 or shared on its line. A save from before version 11 turns
  its timetable into all three plans (`OldTimetable`).
- `FixPointers_LINE` deletes a line whose group did not load. Vehicle and station ids are checked at use, not on load.

## Gotchas

- `peeps_line cover` knows the departures of today and yesterday only, so more hours back lists nothing older.
- `DeleteOrder` at a position past the list deletes that vehicle's whole list, which on a line leaves the line first.
- `linev` prints `RoadVehicle::blocked_ctr`, so a road vehicle stuck in a queue shows as `blocked <retries>`. The figure is
  ticks on the realistic model and half the ticks on the original one (`RoadBlockedRetries`).
- `peeps_line human <company>` stops a company's AI first, since an AI sells line vehicles waiting stopped in a depot.
- A late line claim, or one from another day, falls outside today's projected schedule, so it sets no `LastDispatch`.

## Open points

- Buses and coaches show no line colour: their art paints only the first company colour, and only trams set the 2CC
  flag. Picked: a second-colour band on the bus and coach art, a separate item.
- A station removal that puts a leg past a member plane's range is not refused: the plane that cannot share the
  rebuilt list waits in a depot.
- Load does not check station or vehicle ids, which are checked at use. An edit to a line with no vehicles applies at
  once.
- The line window computes its disabled buttons when it opens, so a change of local company leaves them stale until
  it reopens.
- In the board's combined mode a waiting time of 0 shows arrival and departure at one time.
- The board ignores the window's cargo and order filters, and a run no vehicle holds names the line's first member.
- Left behind counts every passenger waiting for the next stop, so another service's riders there count too.
