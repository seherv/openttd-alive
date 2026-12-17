# Loading status (2026-11-12)

Decided (user, 2026-11-12, direction 3 of three, DESIGN.md Service start without a wake-up visit). A vehicle at a stop
shows why it sits there, on the map, in its own window and in the station window. Today all of it reads "Loading /
Unloading", and the map tag shows an up arrow on a full load order even while nothing comes in
(`CalcPercentVehicleFilled`).

## States and colours

One colour per meaning, the same in all three places:
- white: cargo moves, or the stop got that cargo in the last 2 peep hours (amended 2026-11-12,
  [freight-flow-pace.md](../design/freight-flow-pace.md)),
- grey: waiting, nothing wrong,
- orange: cargo held aboard, the player has to act.

| State | Map tag | Vehicle window status bar |
|---|---|---|
| loading | `62%↑` white | Loading coal |
| loading on a full load order | `62%↑` white | Loading coal, full in about 9 h |
| unloading | `62%↓` white | Unloading coal |
| both | `62%↑↓` white | Loading coal, unloading steel |
| none of the cargo reached the stop in 2 peep hours | `62%` grey | Waiting for coal, none here |
| as above, and every producer by the stop is out of its input | `62%` grey | Waiting for dairy, no milk delivered |
| cargo here routed through another next stop | `62%` grey | Waiting, the coal here goes via Brück |
| line departure | `08:40` grey | Departs 08:40 |
| held aboard, the taker's intake is closed | `80%` orange | Holding coal, Stahlwerk is full |

- An arrow shows only while cargo moves or arrives. A waiting or held vehicle has none.
- The fill time is the vehicle's room, plus the room of vehicles loading that cargo ahead of it, over what reached
  the stop in the last 2 peep hours. Under 1 h it reads "full in under an hour".
- A mixed load takes the most urgent state: held, then moving, then waiting. The status bar names that state's cargo.
- "Goes via" names the next stop holding the most of that cargo. The time is the status bar clock's.

## Held on the move

Decided: held on the move (user, 2026-11-12, option A of three: keep moving and stay orange; wait at the stop; leave
as is). Freight aboard bound for a stop whose taker's intake is closed keeps the vehicle orange until it unloads. It keeps
moving, its status bar reads "Holding coal, Kraftwerk is full, heading for Kraftwerk Süd", and its map tag is orange at
every stop it calls at, the mine included. Held still ranks first. When the intake opens and the cargo unloads, the
vehicle reads as normal again.

## Station window

- A "Vehicles here" block lists each vehicle at the stop (`Station::loading_vehicles`), one row each, in columns:
  vehicle, cargo, fill, state. The state word takes the state's colour. A row opens its vehicle.
- With no vehicle there the block reads "none" in grey, so the window keeps its shape.
- The block grows to the most rows it has shown and never shrinks while open, as the window's other lines do. Past 6
  rows it ends with "and 3 more".

## Built (2026-11-12, jgrpp 75b2c995eb to 78d46c3847)

- `src/peeps/peep_loading.{h,cpp}`: `GetLoadingStatus` reads saved state only and picks one state at each paint, for
  the status bar (`vehicle_gui.cpp`) and the block (`station_gui.cpp`, `WID_SV_VEHICLES`). The game loop never calls
  it: `LoadUnloadVehicle` only places the map tag, and a 250 ms GUI timer refreshes each tag on screen
  (`IsTextEffectOnScreen`), so an off-screen tag catches up once scrolled to. The block repaints on its own 1 s timer,
  since a loading round dirtying it would rebuild the whole station window.
- Arrivals: `GoodsEntryData::arrivals` adds cargo per next hop as it reaches the stop, in 3 peep hour buckets counted on
  `_scaled_tick_counter`. Each link graph job's install drops hops idle 3 hours. Saved in STNN
  ([peeps-save.md](../peeps-save.md)). Only the loading status reads it, but a cargo's station data stays until it
  empties.
- Fill rate: the larger of the last two whole hours' mean, the last hour when the one before got nothing, and the current
  hour when the two whole hours before it got nothing, over the vehicle's next hops. Directed cargo still waiting for a
  route is never counted, since no vehicle loads it. Cargo already waiting for the vehicle counts against its room, and
  so does the room of vehicles ahead that share a next hop. From 48 h it reads in days.
- Order: held, then moving (loading, unloading, both), then a line departure, then loading on a recent arrival with no
  cargo here yet, then waiting. Within one state the cargo with the most room is named. Nothing left to do reads
  "Waiting to leave" in grey, as does a full load of any cargo once one cargo fills.
- Held: freight bound here while a taker's intake is closed, or while the vehicle still unloads once the taker's room ran
  out. With the intake open, freight loaded here looks the same aboard, so a vehicle done unloading never reads held.
  The status bar leaves the amount out once it names the taker, since at the default width it pushed the taker off.
  "Goes via" leaves the amount out for the same reason. The station window row reads "Waiting, goes via Brück".
- Held on the move: a routed packet counts only when its destination is the vehicle's next call, since further on its
  route may change vehicle. Other freight is bound for the next order that unloads it, accepts it or has an industry
  taking or refusing it. A transfer or conditional order ends that search, and via orders and the stop the vehicle is
  at are passed. Either way the freight counts as held only when that stop's order unloads it, the stop has lost
  acceptance and a taker by it has closed its intake, so another taker in reach clears it. It skips the catchment scan
  `PeepIntakesWithhold` runs, too slow for a repaint. At a stop, freight getting off there is left out.
  `GetHeldOnTheMove` checks from the current order. The status bar drops the speed for it, as the amount, and
  repaints each second. A lost vehicle keeps "Cannot reach". The held part comes first, so at the default window width
  the destination is what gets cut off, never the taker.
- Measured with `peeps_cargoline` from a spawned mine on `ai4sets.sav`: a full load plane whose mine stopped at 02:30
  read "Loading coal, full in about 2 h" at 03:00 and grey "Waiting for coal, none here" from 04:00 on. With the power
  station's intake kept closed, the plane flew back to the mine with its coal, orange.
- The block is at least 300 wide. The name column grows to the longest name, at most a third of the block.
- Status bar tooltip (2026-11-13, [producer-store.md](../design/producer-store.md)): on a full load with a fill time,
  or waiting with none here, `WhyText` names the biggest producer of the cargo by the stop and what all of them made a
  peep day last month, the day figure the industry window shows, since an hour of milk rounds to 100 litre steps. A
  full load adds the stop's day share for the vehicle's next stops when under 3/4 of that, the room left aboard and the
  room of vehicles loading ahead. A producer out of input reads "Central lechera has no milk in stock to make dairy".
  The start/stop widget shows it above its own tooltip, and the station window row reads "Waiting, no milk delivered".
  A status bar too narrow for the bar's no-input text shows the row's shorter one, so long cargo names keep the cause.
- `FindProducers` finds the industries feeding the stop by its catchment tiles and their `stations_near`, since
  `Station::industries_near` lists only industries that accept cargo, so never a farm.
- `PeepMissingInput` names the input only for a crew that keeps stock: its main input when out, else, when all inputs
  making the cargo are out, the one with the highest delivery pace, so a dairy fed only beans names beans. One that
  makes the cargo on its own rate is never starved.
- `peeps_loading [station...]` prints each loading vehicle's status, then its tooltip text. `peeps_cargoline ... empty full` makes a full load
  line that leaves its cargo at the far end, so a mine stop loads white with a fill time.
