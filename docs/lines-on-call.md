# Lines: freight departures on call

How a freight line's departure asks whether it runs. Read before changing stayed in departures or what a freight
vehicle does with cargo it could not deliver. The rule itself, the book it reads and vehicles without a line are in
[freight-book-code.md](freight-book-code.md). The design is in
[design/freight-departures-on-call.md](design/freight-departures-on-call.md), claims in
[lines-departures.md](lines-departures.md).

## Which lines

- `LineOnCall` (`peep_line_call.cpp`): the line has members and none has passengers or mail as its main cargo.
  `LineVehicleMainCargo` is the cargo a consist has the most room for by weight, so a freight plane's mail hold never
  decides its line. A line off call runs every departure as before.

## The call

- `AnswersCall` (`peep_line.cpp`) asks `AskFreightCall` each time a vehicle would move for a departure. It reads saved
  state only, so a server and a joined client answer alike. A vehicle let go gets its plan in the book at once
  (`PlanFreightRun`), so the next one asked sees its freight and room taken.
- `LineVehicle::let_go` marks one the call let out of its depot, or on an empty run, until its departure. It then leaves
  with whatever it carries, since the trip to its stop is already driven.
- A vehicle about to run empty to the other terminus asks without what waits at the stop it stands in (`passed`), since
  it would leave that cargo behind. With nothing to fetch elsewhere it stays in and holds the next free departure from
  its own end.
- A vehicle with freight aboard no buyer has room for goes to the depot like an empty one, when its next departure is
  over an hour off and the trip fits. One with nothing to run for goes even for a nearer departure, so its stop is free
  for a loaded one.
- A full load order holds a vehicle of an on-call line only as a transfer feeder (`LineFullLoadHolds(v, row,
  cargoes)`, which `LoadUnloadVehicle` reads for `waits_for_full` with the cargoes that wait). The order holds
  when every freight cargo among them that the vehicle loads at the row is next unloaded by transfer orders only.
  `NextUnloadRows` finds those rows: it walks as `LineNextCalls` does, by row, and on past a stop that does not
  unload the cargo. With one plain unload among them the order holds nothing, since that buyer can run low and the
  call then sends a part load. Off an on-call line it holds as in stock. A train longer than its platform still
  pulls its unfilled parts in. Without a line the call waits for the full load in the depot
  ([freight-book-code.md](freight-book-code.md) The call).
- On a line the orders window greys the two full load entries of the load menu where one would hold nothing
  (`OrdersWindow::FullLoadIdle`), with a tooltip that says why. The button and its hotkey still clear a full load
  that is set (`FullLoadToggles`). The cargo type load window is not greyed (default). Without a line nothing is greyed.
- A full load that holds nothing shows no hours to fill in the loading status (`FillPace`).
- A held feeder's departures read missed, as any full load wait does. The supply row and its Set times fix cover it
  ([line-supply.md](line-supply.md)).

## Stayed in

- `StayIn` records the held departure in `Line::taken` with `LineTaken::stayed_in`, so no other vehicle claims it and
  the strip never calls it uncovered. The vehicle then holds the first free departure from the same terminus.
  `LineVehicle::stayed_in` marks the vehicle until a call lets it run.
- The stop's departure board leaves out a stayed in departure (`peep_line_board.cpp`). It still shows the departure a
  stayed in vehicle holds next, since the call it asks then can let it run.
- The line window shows each departure's load of yesterday (`LineTaken::load`, in kg through `WeightOfNUnits`, shown
  in tenths of a tonne) or "stayed in". The vehicle's status names the reason and the next departure, as in "Nothing
  to carry, next HH:MM" ([freight-book-code.md](freight-book-code.md) Why it stays).
- Saved: `load`, `stayed_in` and `let_go` for each line vehicle and each taken departure
  ([peeps-save.md](peeps-save.md)).

## Freight kept aboard

- Freight a full taker refused stays aboard as `MoveToAction::Keep`. `Vehicle::kept_on_arrival` counts the units at
  the front of the kept cargo that were aboard before the stop's loading began, saved from version 79. Cargo appended
  as Keep merges only into the last packet, so cargo loaded during the stop never mixes into those units.
- While any vehicle stands at a stop, on a line or not, `UnloadKeptFreight` (`economy.cpp`, called from
  `LoadUnloadVehicle` and `Vehicle::HandleLoading`) stages those units for delivery as soon as the takers there have
  room, so they unload without the vehicle leaving. Freight loaded during the stop is never unloaded back, and
  freight never returns to the industry it came from. Freight that came in by transfer unloads as well.
- It skips a no unload or transfer order, a stop that does not accept the cargo, and a train loading through its
  platform, whose parts outside pay as they pull in.
- A stayed in vehicle with such freight shows the cargo and that its buyers have enough. One that is only loading does
  not.
- A vehicle loaded from a save older than version 79 has no count, so it unloads kept freight only from its next stop.

## Test commands

- `peeps_line call <vehicle>` prints its plans in the book, each cargo's part and the verdict.
- `peeps_line cover <line> <hours>` ends with `covered N,stayed in N,missed N`.
- `debug_level misc=3` logs each ask and each stayed in departure as `line,<id>,vehicle ...`.

## Known limits

- A taker that never opens again keeps its line in for good: a shelf with no room, or a second input whose main input
  never comes. Before, such a line ran every departure with freight nobody took.
- A vehicle stuck on the road keeps its room and freight in the book for a peep day, a ship for two.
- A loaded vehicle can still leave without a call when no free departure lies within 2 days, or its hold is more than
  `LINE_LATE_TICKS` away.
