# Receiving hours

When industries take deliveries, and what a freight vehicle does at a door shut by the hour. Read before changing
when an industry takes cargo, the wait at a stop or the call's arrival test. The design is in
[design/receiving-hours.md](design/receiving-hours.md), the call in [lines-on-call.md](lines-on-call.md).

## Hours

- `peep_receiving.cpp`: `PeepIndustryReceivingHours` reads the type's hours class (`PeepIndustryHoursOf`, the shift
  badges of [design/industry-shifts.md](design/industry-shifts.md)). Round the clock takes deliveries at any hour, two
  shifts 06:00 to 22:00, day, stores and vanilla types included, 06:00 to 18:00. `PeepReceivingClass` takes an
  offshore platform round the clock, since its crew works day and night on its own rota, which a badge would roster.
  It takes a store with night staff (`PeepStoreNightJobs`: the city hospital, police and fire stations) round the
  clock too (user, 2026-12-03).
- `PeepIndustryReceivesAt(industry, tick)` and `PeepIndustryOpensAt` follow the peep clock of `_state_ticks` and the
  badge table only, so a server and a joined client agree. Nothing is saved.
- A shut door is a delivery-time check, never an acceptance change. `PeepIndustryRefusals`, tile acceptance,
  `ForAcceptingIndustries`, the "no longer accepts" news, `StationCargoTakers` and linked production never see it, so
  nothing flickers twice a day. Need, stock and shopper logic do not read it.
- Houses, transfers and loading have no hours. Nor has a train, ship or plane, which drops in the yard (below).

## The door at delivery

- `DeliverGoodsToIndustry` skips a taker whose door is shut, as it skips one with no room, unless the freight is a
  yard drop (`yard`). Passengers and mail have no hours (`DeliveryKeepsUntaken`).
- `StationCargoRoom(st, cargo, arriving, at, yard)` counts only takers open at `at`, and with `yard` the shut ones
  too. Unloading passes `_state_ticks`, the call the vehicle's arrival. From the room of takers whose door is shut
  now it takes off what the vehicles waiting at the stop hold for a door (`HeldAtDoor` with no front). A call that
  asks about an arrival after opening then leaves out the room a waiting truck fills first.
- `PrepareUnload` passes `Stage` the room of the takers shut now (`DoorRoomAt`). Freight past the open room that a shut
  taker has room for stays aboard as `Keep` with its destination (`at_door`): no reroute, no refused or past room
  count, and an unload order keeps it as a plain one does. A transfer order still puts it off. What the shut takers
  have no room for is refused as before. A yard drop keeps nothing for a door.
- `DoorRoomAt(st, cargo, front)` takes off what the vehicles before `front` in `st->loading_vehicles` hold for the
  stop (`HeldAtDoor`, `VehicleCargoList::KeptBoundFor`). The list is saved in arrival order, so the first vehicle to
  arrive holds the door's room and a later one is refused past what is left. A stopped or crashed vehicle holds none.
- Limits of that hold: vehicles at two stops near one buyer each see its whole room, and a door that shuts on a
  vehicle mid-unload adds to its hold after later vehicles took theirs. Whoever then unloads second at opening is
  refused as at a full buyer.
- A door that shuts mid-unload keeps the rest through `KeepUndelivered(..., door_room)`, which keeps its
  destination. Only what the shut takers have room for counts as at a shut door, the rest as refused.
- `Vehicle::LeaveStation` clears the routing of freight still bound for the stop it leaves (`UndirectBoundHere`), as
  refused freight's, and counts it refused: freight whose door room another vehicle took, or that the vehicle left
  with after a skip, a depot order or an order change. A no unload part keeps its freight bound.
- `peeps_stuck` counts it as `at a shut door`, apart from the refused counters.

## The yard drop

- `VehicleDropsInYard(front)` is true for every vehicle but a road vehicle (trains: user, 2026-11-17, ships and
  planes: user, 2026-12-03, since one waiting at a door held the only berth or stand all night). Its freight is set
  out in the yard, on the quay or on the apron at any hour, so it never waits at a shut door. Road vehicles wait.
  The lines below say train for any such vehicle.
- `PayFinalDelivery` passes it down to `DeliverGoodsToIndustry`, which then skips the hours test. The freight counts
  in the taker's stock at once (default), so nothing is saved and no yard stock exists apart from the plant's.
- A train's room is `StationCargoRoom(..., yard)`: the open takers' room, plus the shut takers' room less what the
  waiting vehicles hold. A truck that came first keeps its place, and the train is refused past what is left, as
  at a full buyer.
- `DoorRoomAt`, `KeptRoomAt` and `VehicleDoorWait` give a train no door room and no wait, and a train in the loading
  list holds none against others. A train still unloading has staged its drop, and what of it is past the open
  takers' room fills the shut ones, so `DoorRoomAt` takes that off a truck's door room (`StagedForDelivery`).
- Limit: a yard drop splits among the takers by need, not by which taker a waiting truck holds room at. Only the
  stop's total is kept for the truck, which is enough while every hours class opens at 06:00.
- The call passes `VehicleDropsInYard(v)` to `ReadUnloadStop`, so a train's departure never stays in for a shut door
  and its parts name no shut taker.
- `GetLoadingStatus`: a train whose room ran out reads as held by a full buyer even while a shut taker has room
  that a waiting truck holds.

## The wait

- `Vehicle::HandleLoading`, after `UnloadKeptFreight`: while `VehicleDoorWait` finds kept freight a shut taker has room
  for, the vehicle stays in the stop. At opening `UnloadKeptFreight` stages it and the vehicle goes on. Any stop, any
  road vehicle, on a line or not.
- `VehicleDoorWait` has `UnloadKeptFreight`'s guards: a no unload or transfer order, a stop that does not accept the
  cargo, a yard drop and cargo loaded at this stop never wait (`KeptFromBefore`,
  `VehicleCargoList::FirstKeptFor`). It names a taker with room that is not the freight's own source. It reads
  everything each tick, so it ends at the next opening at the latest, or
  sooner when the takers fill or go.
- Each tick of the wait moves a tick from `current_order_time` into `lateness_counter` (when the timetable started),
  so an automated or autofilled timetable never learns the wait as time at the stop, and lateness stays true.
- Each tick of the wait also takes back the running tick `Tick` counted, so it costs no running cost and no wear.
- On a line (`OnLineVehicleDoorWait`): mid-run each tick moves `departed_at` on, so the measured leg and the arrival
  estimates leave the wait out. At the terminus whose departure it holds, each departure that comes due reads as
  stayed in (`StayIn`), never missed, and the vehicle then waits for its next free departure.
- A long wait mid-run makes the vehicle late for its next held departure. It claims at its terminus as any late
  vehicle does ([lines-departures.md](lines-departures.md) Claims): the latest free departure already due, or the next.

## The call

- `ReadUnloadStop` counts a stop as somewhere only when a taker with room is open at the vehicle's arrival there
  (`CallArrival`): standing at the stop, now; else the held departure, or now when later, plus the stop's offset in
  the measured run (`LineRunCalls`), on this run or the next one from the far end. With no measured leg, now.
- A stop whose takers with room are all shut then names one (`LineCallCargo::shut`). `ShutOut` is a part that wants
  to run and only the door keeps in.

## What the player sees

- Status bar, station row and line list: "Waiting, <industry> opens 06:00" (`LoadingState::AtDoor`).
- A full buyer still reads "Holding <cargo>, <industry> is full". A room that ran out reads so only when no shut
  taker has room.
- A departure stayed in for a shut door reads "<industry> closed on arrival, next HH:MM", in the depot as
  well, and "<industry> closed on arrival" in the line list (`LineShutOnArrival`, asked again when drawn).
- The industry window: "Takes deliveries by road 06:00 to 18:00, at any hour by rail, sea or air", or "Takes
  deliveries at any hour",
  under its inputs.

## Test commands

- `peeps_hours <industry>` prints the class, whether it is open and when it next opens. `peeps_hours force <type>
  <day|two|clock|badge>` gives a type a class until the next load, on every side of a network game, never before a
  join.
- `peeps_line call <vehicle>` adds `shut type <t>` to a part whose takers with room are shut on arrival, and the verdict
  `stays for a shut door`. `peeps_stuck` ends with `at a shut door N`, the units kept for a shut door since the start.
- `peeps_trainline <company> <LABEL> <industry> <length> [station]` lays a test train line that ends by the
  industry ([test-command-gotchas.md](test-command-gotchas.md)), for a train at a shut door. `peeps_cargoline`
  does the same for planes.
- A store's or plant's intake opens or closes only at peep midnight, so a test that empties a taker at night sees its room at
  once only while its intake is still open from the day before.
