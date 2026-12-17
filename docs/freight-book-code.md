# Freight book, call and wait

How a freight vehicle plans a load, what keeps it in, and where it waits without a line. Read before changing the book,
the call's rule, the load cap or the depot wait. The design, its cases and joins are in
[design/freight-waits-off-a-line.md](design/freight-waits-off-a-line.md). What only a line does with the call is in
[lines-on-call.md](lines-on-call.md).

## The book

- `PeepWorld::freight` (`peep_freight_book.{h,cpp}`) holds one `FreightPlan` per company vehicle and freight cargo:
  room set aside per buyer, freight it goes to fetch per pool, and what it has aboard with no room.
- The load, the call and the wait write it only through `PlanFreightRun` (a vehicle let go), `UpdateFreightPlans` (what
  it does now) and the `OnFreightVehicle...` hooks. `FreightBook::Set` and `Drop` keep the sums.
- `OnTick_FreightBook` writes every plan again once in 300 ticks, spread by vehicle number, for what no stop sees: a
  room that changed, a stopped vehicle, edited orders.
- A buyer is one industry input, one company tank at a depot or airport, or its power credit, the same from every stop
  that reaches it. `StationFreightTakers` (`economy.cpp`) lists a stop's buyers with their room, need and whether low.
- A place where any amount gets off has no buyer and no cap: a transfer, houses, an unload order with no taker.
- `FreightLap` walks the orders once from where the vehicle is and places freight as a delivery would split it: stores up
  to their own shoppers' use, then by need, then evenly. Its remainder is fixed, since the book never draws a random
  number.
- Who takes freight depends on the stop it was loaded at, which never counts as its own drop. So every question takes
  `from`: the pickup's station, or the first station of what is aboard.
- `Onward` is who takes freight from one stop past the vehicle's own stops, carried on by other vehicles. `OnwardStops`
  reads the stop's planned routes. With none planned (before the first plan, after weeks with no freight) it walks the
  link graph from the stops where the freight gets off.
- For freight aboard with no destination, the takers further on count only where a planned route leads on from one of the
  vehicle's stops (`GoesOn`, `RouteFinder::CanPick`). That is how a stop decides to take it off
  (`VehicleCargoList::Stage`), so a vehicle never drives round with freight that stays aboard at each stop.
- `OnwardRoom` is the room of those takers less what waits for them where the freight changes (`WaitingFor`). What
  another vehicle claims of that pile is left out, since its plan has the room. The vehicle gets shares for them.
- Its freight with no room counts as short for them only against other feeders (`FreightShortBuyer::further_on`), never
  against the vehicle that carries it on, or each will wait for the other.
- What a stop is still taking off for another vehicle (`leaving`) counts neither as aboard nor as waiting at the stop.
  It keeps its shares until it is off.
- All times are in `_scaled_tick_counter`, so they hold at any day length.

## The call

- `AskFreightCall(v, passed)` (`peep_line_call.cpp`) gives a `FreightCall` with one `LineCallCargo` per freight cargo.
  `FreightCall::Runs` decides. It reads the book and never writes it.
- On a line one cargo that runs sends the vehicle. `LineCallCargo::RunsWith` (`peep_line.h`) runs a lap that carries
  anything when it fills the vehicle, when a buyer is low, when the vehicle has waited a peep day and all it has aboard
  fits, or when nothing was fetched at a pickup of the lap for a peep day and all of it fits.
- Without a line the load counts over the whole vehicle (`WholeRuns`, rule in
  [design/freight-load-rule.md](design/freight-load-rule.md)): the laps of all its cargoes against the sum of their
  `Full()`, in tenths of a whole unit so cargoes counted in tenths add up. It runs at 80% (`WHOLE_LOAD_PERCENT`), or at
  a quarter (`EARLY_LOAD_PART`) when a shop or fuel tank about to run out gets a share of the load.
- A cargo nobody buys, or with nothing aboard and no stop of its orders that gives it (`supplied`), counts in neither
  sum, so a hold with no producer never keeps the vehicle under 80%.
- A full load order at one of its stops replaces that share without a line (`FullLoadsOf`): each such row needs the laps
  of its cargoes at `Full()`, all of them, or any one for full load any. Only cargoes that stop gives
  (`StopGivesFreight`) and somebody buys are in the row, so a hold with no supply never holds it.
- `no_buyer` (`NobodyBuys`) marks a vehicle none of whose freight has an outlet: no drop at another stop and nobody
  further on. It never runs.
- Low is under 2 peep days of use (`TAKER_LOW_DAYS`), about to run out under 1 (`TAKER_RUNNING_OUT_DAYS`). A store's
  shelf answers through `PeepShelfLow`. Only a shelf or a company fuel tank slot is ever about to run out: a factory
  judged by stock over flow uses up all it gets, so it would always read so. A draft is `running_out` only when
  `Place` gives such a taker a share.
- The door is read at arrival: a line's by its measured legs (`CallArrival`), without a line at top speed in straight
  lines (`RoundArrival`). Ships, planes and trains that drop in the yard skip it. A taker further on has no arrival here,
  so its door counts as open.
- `passed` is the stop the vehicle stands in after a run that found nothing there.

## The load cap

- `FreightLoadRoom` caps each load step (`economy.cpp`) at the vehicle's own shares plus the free room at its buyers. A
  ship takes the smaller of this and its depth cap.
- With freight aboard and the cap reached, a full load order counts as full, so the vehicle leaves. An empty one waits for
  room, unless nobody on its way takes what the stop has (`FreightHasOutlet`).
- A stop gives packets in order, for whichever stop. What it gave for takers further on with no room (`past_room`) uses
  up the rest of the cap.
- A full load order holds a vehicle on call at the stop only as a feeder to a transfer (`LineFullLoadHolds`), or where no
  depot is in reach. Without a line the call holds it in the depot instead.

## The wait without a line

- `PeepWorld::freight_waits` (`peep_freight_wait.{h,cpp}`) has one record per vehicle: `Leaving` the stop, `ToDepot`,
  `InDepot` or `NoDepot`.
- `IsFreightOnCall(v)` says which vehicles wait: a company's, off every line, freight by its main cargo, orders with two
  stops or more, no scheduled dispatch, no refit order. Trucks, trains, ships and planes alike.
- `FreightHoldForDepot`, called as a vehicle is done at its stop, asks the call where a round ends (`EndsRound`). The
  next tick sends it, since a train sent from inside its controller can reverse in the middle of a move.
- A round ends where freight loaded at another stop is set down (`SetDownAt`), to a taker or to change vehicles, unless
  what is aboard has room at a stop ahead before the next pickup. Where it only changes vehicles, a load for a drop-off
  ahead drives on past pickups too. A vehicle with no buyer ends it at any stop.
- It waits in the depot a line's idle vehicle would take (`IdleDepot`), within 64 tiles or half its lap. With none, it
  drives its orders and asks again at the end of each round.
- In the depot it asks every 300 ticks. `SkipIdleStops` starts it past stops where it has nothing to do, up to a
  conditional order. A stop that only takes freight off counts only with freight for it aboard.
- `KeepWaitingLinks` refreshes the links of its orders at each ask that keeps it in, on a line too. Without it new orders
  it never drove have no link, so no freight is sent their way and nothing will ever call it out. It refreshes at full
  capacity (`RefreshLinksAtFullCapacity`), since the last stop's refit caps are stale by then.
- A start the game refuses (a train with no power) marks its plans `refused`, on a line too. Its freight then holds no
  buyer until a start works or it stops waiting.
- `VehicleWaitsInDepot(v)` answers for a line and for this wait. Crews, autoreplace, servicing and the windows read it, so
  a waiting vehicle is never taken for one its owner stopped.

### Who ends a wait

- Its owner: Start, Stop, a depot order or a sale wins and drops the record. Stop all in a depot or a list also stops the
  waiting ones, on a line too (`OnWaitingVehicleStopped`), until the owner starts them.
- A line it joins: `EndFreightWait` hands the state over after the orders are shared, so it stays idle in the depot or on
  its way there. Leaving a line starts it.
- A replacement: `OnFreightWaitReplaced` and `OnFreightVehicleReplaced` give record and plans to the new front vehicle,
  from autoreplace and from `HandOverFrontEngine` (`train_cmd.cpp`) when a train's front engine is moved or sold.
- Passengers or mail as its main cargo, scheduled dispatch or a refit order start it. Orders cut under two stops, or a
  train with no wagons, leave it in the depot until they are back.

## Why it stays

- `FreightStayOf(v)` works the reason out when a window draws, and `FreightStayText` words it. Nothing is stored.
- The vehicle window shows: closed on arrival, holding freight no buyer has room for, nothing to carry, others fetch the
  freight, buyers have enough, waiting for a fuller load. On a line the next departure follows. Without a line the
  load and what it needs follow (`FreightCall::Fill`), as "Waiting for a fuller load, 14 of 24", or "Waiting for a full
  load" under a full load order. No other stop buys its freight shows in orange, since only the owner can change that.
- The orders window of a vehicle that waits without a line says so beside Make line (`WID_O_FREIGHT_WAIT`), in orange when
  no depot is in reach.

## Save and checks

- Plans, the last run per pickup and the waits are blocks 14 and 15 of `PEEP` ([peeps-save.md](peeps-save.md)). The sums
  are worked out on load. An older save starts with no plans, and each vehicle makes one at its next stop.
- `peeps_check` prints `freight book` and `freight waits` with every break of the sums, the shares or the records.
- `peeps_line call <vehicle>` prints the plans, the call and what is aboard, from which stop to which. `peeps_when
  <vehicle>` prints the wait and the window's reason.
  `debug_level misc=3` logs each ask as `wait,vehicle ...` or `line,<id>,vehicle ...`.
