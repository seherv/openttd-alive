# Line supply rows

The line window's supply and piling rows for a freight line, and their Set times fix. The rows are in
`jgrpp/src/peeps/peep_line_gui.cpp`, the fix and `LineNextCalls` in `peep_line.cpp`, the stop figures in
`peep_loading.cpp`. The rest of the strip is in [lines-code.md](lines-code.md) Windows, the decision in
[design/producer-store.md](design/producer-store.md).

## Figures

- `LineFreightOf` works them out once per status build, none on a line that carries passengers, since riders keep
  their timetable. For each end and each cargo a member loads there (`EndFreight`), the departures a day it needs are
  the stop's arrivals for the line's next calls over the fleet's mean load, rounded up so nothing piles.
- Arrivals are the fill pace's hourly rate times 24 (`StopDailyArrivals`): paced industry output, transfers and peeps.
  The producer store's pour is a one-off and stays out. The mean load is the members' capacity over their count,
  since whichever vehicle stands at the end takes the cargo. Waiting is the cargo for the next calls plus cargo with
  no destination (`StopWaitingFor`).
- `LineNextCalls(v, row, cargo)` follows the game's rule for routing cargo waiting at a row's station, from the orders
  after the row: `GetNextDecisionNode`, both branches of a conditional, and no hop past a refit depot or a second stop
  at the same station. `GetNextStoppingStation` reads where the vehicle last stopped, so it fits only a vehicle standing
  at the row. `LeftBehind` counts riders by it too.
- Two lines leaving one stop for the same next stop each count all of its arrivals. The fit caps at
  `LINE_MAX_DAY_DEPARTURES`, the most a typed list holds.

## Rows

- Supply row (`SupplyProblem`): takes a terminus's late row when its worst late left late from loading
  (`LineLateCause::Loading`) at an end that waits for a full load. The fit is the most any end and cargo needs
  (`MostNeeded`), since the fix stops the waiting at every end, and the row shows when it is below tomorrow's
  departures inside the window (`LineDeparturesRun`). It names the end's own cargo, the other end's station on there
  and back, or "the other way" on a loop both ways.
- Piling row (`PilingProblem`): at an end where a cargo needs more departures than run and more of it waits than a
  departure carries, since up to a load gathers between departures that keep up. It names the cargo with the most
  loads waiting and that cargo's own need. Its fix sets those times, on a Fleet line buys a vehicle (`SetBuyFix`).
- Rows name an end by `LineEndName`, the way on a loop both ways. `LineStatusWidth` fits a piling row at every end
  the members load at, and a supply row at every end they wait to fill at, with the wider of a minute and an hour wait.
- The fix button's tooltip says full load turns off only when an end waits for one (`LineProblem::full_load`).

## Set times

- `FitLineDepartures` types that many times from the window opening, each rounded to 5 minutes on its own so the gaps
  stay even. On there and back the far end leaves the leg budget (`LineLegBudget`) plus turnaround later, so one
  vehicle shuttles. With no measured leg, and on a loop both ways, whose ways start at one stop, it leaves half a gap
  later. A time past the closing opens the window all day, since freight keeps no night.
- It turns full load off at every end, cargo by cargo on a per cargo order, inside a `LineEditScope` and an
  `AnnounceHold`, so no order sync runs and the measured legs stay. It then settles the ends (`SettleLineEdit`),
  since the edit gives the row's loading to a vehicle parked empty there.
- Test: `peeps_line order <v> load` and `cargoload` set full loads, `peeps_line info` marks an order edit the next tick
  takes in, and `peeps_supply <industry>` feeds paced arrivals.
