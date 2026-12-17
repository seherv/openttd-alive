# Company fuel

Code reference for company fuel, burned by distance driven and charged as its own running cost
([design page](design/town-needs-vehicle-wear-and-fuel.md) Checkpoint: company fuel). Read before changing
`peeps/peep_fuel.cpp`, a vehicle's move loop where it counts distance, or a set's running cost factors. Step 1 built
the burn, the fixed prices, the Fuel row and the details line. Step 2 built the depot tanks
([design page](design/company-fuel-tanks.md)). Step 3 built power credits and the market price
([design page](design/company-fuel-grid-and-price.md)).

## Burn

- Each powered model carries one unnamed badge `peeps_fuel/<kind>/<tenths>`: kind `diesel`, `petrol`, `jet`, `marine`
  or `power`, and tenths of a litre or kWh per 100 km. `BuildPeepFuelBurns` reads them into a table by engine after the
  NewGRFs load. A model with no badge burns nothing, the game's crew van included.
- The badges have no `FEAT_BADGES` item, so the game makes them with no name and shows no badge filter or purchase
  line for them. Each vehicle set declares them in a `badgetable`, which nmlc needs before an item names one.
- A train sums its parts' burns. A multiheaded part adds half its burn, since both heads carry the engine's badge, as
  its running cost does. Articulated parts and wagons carry none.
- Distance counts in advance units, 192 a sixteenth of a tile on an axis and 256 on a diagonal, so a tile is 3,072 units
  and 310 m. A road vehicle adds `adv_spd` for each step of its move loop that no part blocks, a train for each step
  `TrainController` makes, since a train held at a red signal runs its move loop each tick but stays put. A ship adds its steps times
  `GetAdvanceDistance()`, and an aircraft `(spd >> 8)` times `GetAdvanceDistance()` in `UpdateAircraftSpeed`.
- Distance only adds to `Vehicle::fuel.progress`, so nothing draws from `_random`. A company van clears its progress,
  since the game runs vans free. `CopyVehicleConfigAndStatistics` moves the fuel to a train's new head, as it does profit.

## Charge

- `ChargePeepFuel` runs in each type's `OnPeriodic` after the running cost, every 512 ticks at day length 8 or more,
  and prices the consist as it is then. It turns the progress since the last run into
  millilitres or Wh in parts of 1/614,400, each the progress times the burn in twentieths times 31, carries the rest per kind, and prices them.
- Prices sit in `FUEL_SPECS`, in euros a thousand litres or a MWh: diesel and petrol 1,100, jet 600, marine 400, power
  120. Each is the 2020 company price without VAT at medium running costs, risen with `_economy.inflation_prices` like
  other prices. Power sits between Eurostat's 2020 non-household prices for 2 to 20 GWh a year, €0.106 for the EU and
  €0.15 for Germany, and matches `FUEL_PRICES` in `tools/vehiclesets/figures.py`. `FuelPrice` scales every kind by the "Running costs"
  difficulty through `DifficultyCostEighths`, as `RecomputePrices` scales running, and multiplies the liquid kinds by
  the market factor (Market price below). Power keeps its price.
- The charge goes to `ExpensesType::Fuel`, the row after ship running in finances, and comes off the vehicle's profit.
  `PeepVehicleFuel::cost`, `liquid_ml` and `power_wh` hold this year's figures. `ResetPeepFuelYear` clears them at
  year end.
- The details window keeps `Running Cost: … (+44% wear)` and adds a `Fuel this year: €… (… L, … kWh)` line below it
  for a vehicle that burns anything, sized to the kinds the consist burns.

## Tanks

- `PeepWorld::depot_tanks` holds a `PeepFuelTank` by depot, `farm_tanks` one by airport station for all its fuel
  farms together. Sizes: road and tram depots 50,000 L, rail 150,000 L, ship 300,000 L, each farm 1,000,000 L. A tank
  is made at its first fill or visit, so a depot never used holds none. A removed depot or station drops its tank,
  and `OnPeepFuelFarmsChanged` clamps a farm pool to the farms left, or drops it with the last one.
- Fill: `DeliverGoods` calls `FillPeepFuelTanks` before the industries. `PETR` delivered by a station's owner fills its
  airport farms and its depots in the catchment (either tile of a ship depot), emptiest share first, unpaid. Whole
  units go in, the last one spilling past full. The rest goes to the industries and is paid as before, else it stays
  aboard (`StationCargoRoom`, `KeptFreightRoom::tanks`). Another company's station fills nothing.
- Tanked fuel counts as delivered and as sold for its source industry's needs, but not toward town effects, the
  council, profit or the cargo monitor. `PayFinalDelivery` takes the feeder share of all it delivered and pays the
  transfer credits as for a sale, so tanked fuel nets the company nothing.
- Acceptance: `AddPeepFuelTankAcceptance` makes a station accept `PETR` while it has farms or one of its owner's depots
  in its catchment, found by walking the catchment tiles, not the depot pool. Tanks gained or lost send no
  acceptance news (`PeepWorld::tank_accepting`, not saved, listed again after a load's catchments).
- On call: `ReadUnloadStop` counts a stop's tanks as a taker, low when one is dry or holds under two days of what its
  vehicles asked for. Its room counts the line company's tanks, not the station owner's.
- Own fuel: at every depot visit of its company (`VehicleEnterDepot`, serviced or not), or a plane at its airport's
  farms, a vehicle that burns a liquid charges its burn, then takes `since_fill_ml` from the tank into `own_ml`, as much
  as the tank holds, and `since_fill_ml` restarts. `ChargePeepFuel` burns `own_ml` first and buys the rest. A train pools
  its liquid kinds. Power charges from credits instead (Power credit below). A van never fills, since vans run free. A
  vehicle sent to be sold takes none.
- Asked: each visit adds its whole `since_fill_ml` to the tank's asked count, taken or not, so a dry tank still shows
  its use. The low rule, the run-dry date and the tooltip read the last peep day's asks.
- Dry: a tank a draw empties is dry until a delivery comes, and `IsPeepFuelTankLow` counts a dry tank as low. A tank
  that never held fuel is not dry.
- The map tank: `DoesPeepDepotTankHoldFuel(TileIndex tile)` in `peep.h` colours the tank drawn beside a depot
  ([sets-depot.md](sets-depot.md)), true for either ship tile. `MarkTankDirty` redraws the depot tile at every level
  change, both tiles of a ship depot, and the depot windows reading the tank.
- Each peep midnight `RollPeepFuelTanks` closes the day's asks, deliveries and fills, which the depot window reads,
  and digests every tank's level and dry flag into the state checksum.
- A tank's `month` keys its month's deliveries. `ShiftPeepFuelTankDates` moves it with each date shift, from mid
  month, so a jump by whole years keeps the figure whether the caller shifts before or after the date moves.
- Depot window: the fuel line under the staff line shows a bar, the litres, and `full`, `filling` (delivered over
  asked last peep day), `empty, vehicles buy`, or the date the last day's asks empty it, with the year when that date
  is over 330 days away.
  A hangar has only this line, `Fuel farm` or `No fuel farm, planes buy fuel`, and its waits displace the state into
  the tooltip. The details fuel line adds `…, 900 L own` from this year's own burn.
- A delivery into a tank rises as `+12,000 L` over the vehicle, with the income beside it when part was sold
  (`ShowFuelTankedAnimation`).

## Power credit

- `PeepWorld::power_credits` holds a company's `PeepPowerCredit` at a power station in Wh, keyed by station and company.
  2.5 kWh a kg of coal (`POWER_CREDIT_WH_PER_KG`), room 500 MWh (`POWER_CREDIT_ROOM_WH`).
- Grid: `PeepGridPowerStations(tile)` lists the power stations within 128 tiles of a depot, nearest first, from
  `ForEachPowerStationInReach<false>`, the towns' reach code without its nearest station at any distance.
- Entry: at a depot visit of its company, a vehicle that burns power makes an entry at 0 for its company at every
  station in reach, if none was there. A company with no electric vehicles has none, so it sells all its coal.
- Fill: `SplitAtStop` fills credits with the tanks (docs/peeps-industry.md, the shared stop), first to the target of
  the draw average's stock days, then to the room. Coal from the station owner's company fills that company's entries
  at the power stations near the station, lowest against its line first, in whole units, the last spilling at the line. The power station must take coal from that station: no other company is its exclusive supplier, and the
  player has not switched it off as the station's coal taker (`IsPeepTakerOff`).
  The rest sells as before, else stays aboard (`PeepPowerCreditRoom` in `StationCargoRoom` and `KeptRoomAt`).
  Credited coal counts as delivered and sold for its mine, not toward the station's stock, and pays transfers as
  tanked fuel does. `CargoPayment::credited_wh` sums it for the rising `+12 MWh`, whole MWh, at least 1.
- Acceptance: `AddPeepPowerCreditAcceptance` keeps coal accepted at a station whose owner's credit has room at a power
  station near it whose stock intake closed, if the station would take coal with the intakes open, so a full stock never
  stops the credit refilling. A full credit lets the coal go elsewhere. Deliveries fill the credit and charges draw it,
  so the acceptance comes and goes too often for news, and it sends none (`PeepWorld::credit_holding`, not saved,
  listed again after a load's catchments).
- Draw: at the same visit, the vehicle takes `since_fill_wh` from the credits in reach, nearest first, into `own_wh`,
  and `since_fill_wh` restarts. Each credit records what it gave in `drawn_today_wh`, and what none held spreads over
  the credits a stop can fill (`SpreadPowerDraw`), so an empty credit still asks for coal. Midnight moves the saved
  `draw_wh` a quarter of the way to the day's draw. `ChargePeepFuel` burns `own_wh` first and buys the rest. `own_year_wh` is this year's
  own power, shown as `…, 900 kWh own` on the details line.
- Each visit that asked for power adds to the depot tank's `charges_today`, rolled to `charges_day` each peep
  midnight, so a depot's tank exists from an electric vehicle's first visit.
- A closed power station drops its credits (`ForgetPeepPowerCredits` from `ForgetPeepPowerStation`), and a company
  that closes or merges drops all of its own (`ForgetPeepCompanyPowerCredits` from `ForgetPeepCompany`). `FitPeepPower`
  drops credits of an industry that is no power station after a load or a NewGRF change.
- Depot window: power shows on the fuel line for 12 economy months after a vehicle last charged there (the tank's
  `charged_month`, shifted with the dates), `Power: 340 MWh` (the owner's credits in reach) or `Power: no grid,
  vehicles buy`, after a thin divider. The tooltip names the nearest station holding credit and the vehicles that
  charged. A power station's industry window lists each company with credit there and its MWh, 0 included.

## Market price

- `PeepWorld::fuel_market` holds the factor, the target and the last factor the news reported, in 65536ths
  (`PeepFuelMarket::ONE`), and the supply and burn in mL as 3 monthly buckets, this month first.
- Supply: `HandOverDelivery` calls `OnPeepRefineryDelivery`, which adds 750 mL of fuel a litre of `OIL_` handed to an
  industry that makes `PETR`. Burn: `ChargePeepFuel` adds every liquid it burns, own fuel included. Residents and
  vans stay out.
- `UpdatePeepFuelMarket` runs in `CompaniesEconomyMonthlyLoop`. The target is `IntSqrt64` of burn over supply in
  2^32ths, both shifted right alike until the burn fits 31 bits, clamped to 0.7 to 1.5. With no burn the target is 1,
  or 0.7 when oil came in. With burn and no oil it is 1.5. The factor moves toward it by at most a tenth of itself,
  then the buckets shift. Integer math only, since the friend plays on Windows.
- Oil reads short while the target is above 1.1, plentiful below 0.9, else even (`PeepOilSupplyString`).
- Load fails a market factor, target or reported factor outside 0.7 to 1.5.
- News: once the factor has moved a tenth of the last reported factor, an economy item reads `Fuel prices rise!` or
  `fall!` with the diesel price a litre. When oil reads short or plentiful, the item says so too.
- Finances window: the diesel price row under the Fuel row ([ui/finances-window.md](ui/finances-window.md)).
  `PeepDieselPriceText` formats the price in cents through the currency's rate and symbol.

## Buy window

- The buy window's and the new model preview's running cost line adds a fuel estimate for a model with a burn, marked
  `~`: `Running Cost: ~€3,500/year`, then `Runs on electricity, 130 kWh/100 km` under it (user, 2026-12-10,
  [ui/vehicle-windows.md](ui/vehicle-windows.md)). A model with no burn keeps the plain line.
- The estimate is `PeepEngineYearFuelCost`: the set's `peeps_year_km/<km>` badge, km an original year of service
  (365 days of 74 ticks, the span `Engine::GetRunningCost` counts), times the burn at today's `FuelPrice`. It is
  scaled to the shown year as the running cost is, so a game at a longer day length shows more fuel a calendar year.
- The km are what the set's money table drives a model all day (`original_year_km` in figures.py), the distance whose
  fuel `set_running` took off its running. At day length 28 and the 2020 price the fuel part is the table's fuel.
- A loco with a design train shows the whole train's fuel, since only it burns, while its running lost only its
  price share of that fuel and the cars lost the rest. So a Taurus shows more than its money table year, its
  coaches less, and the train adds up.
- Both halves are whole money an original year before the day length multiplies them, so the total moves in steps of
  the day length. Both follow the "Running costs" difficulty, so the default low shows 0.75 of the money table's total.
- It assumes bought fuel: fuel from company tanks or power credits costs less.
- The running cost sorts and power or capacity against running cost use the total, details beside the rows too
  (`Engine::GetRunningCostWithFuel`). The fuel market step refreshes the buy, template and autoreplace windows.
  The vehicle details window keeps running cost and fuel this year apart, and template totals leave fuel out.

## Sets

- `tools/vehiclesets/figures.py` holds each figure's `Burn` with its source, the prices in `FUEL_PRICES` and a typical
  year's distance by mode (`year_km`, at `PLANE_SPEED` 4 for planes), driven at the built pace (`TripModel.pace`).
  `set_running` takes that year's fuel off the figures' running cost, so running plus fuel stays near the real figure.
- Fuel is charged at its real price whatever the mode's money level, so on a cheap mode it takes a bigger share. A
  model whose fuel would take over 90% of its running keeps the other tenth as its set running and costs more than
  its level. Only the Gravita does: £18,800 of fuel a year against £14,700 of running, so about £20,300 with fuel.
- A train pools its fuel over the whole train by price share, as `rail_hour` pools running, so wagons and coaches lose
  running too. A locomotive's printed fuel can exceed its own running for that reason.
- Each generator prints `less fuel £… at … km a year` beside running. Rerun the generators, never edit their output.
- `figure_badges` gives each model with a burn its `peeps_year_km/<km>` badge beside `peeps_fuel/<kind>/<tenths>`.

## Save

- `PEEP` holds each vehicle's fuel, own fuel and own power, the tanks with their charges, the credits and the market
  ([peeps-save.md](peeps-save.md)). The finances keep a 17th row for fuel.

## Test

- `peeps_fuel <vehicle>... | all [company]` prints each burn, its price, and this year's litres, kWh and cost.
  `peeps_fuel company` prints each company's Fuel row beside its running rows, and `finances <company>` opens its
  finances window for a shot.
- `peeps_fuel tank <x,y> [litres]` prints or sets a depot's tank, or a hangar's airport farms, `tanks` prints every
  tank, and `own <vehicle> [litres]` a vehicle's own fuel ([test-commands.md](test-commands.md) Where they run).
- `peeps_fuel stations` prints each station that reaches a tank, with its fuel takers, whether it accepts fuel and its
  tank tiles. `haul <LABEL> <station> <units> <depot x,y> [engine]` buys a lorry for that cargo, `PETR` or `COAL`,
  in that depot, loads it as if from the company's farthest station and sends it to unload at the station, to check
  a delivery by hand. On the standing save a lorry sent at the start went home unloaded, and PeepsAI sells vehicles
  off its lines at each month change, so send it with `peeps_airport after 9500`, 9,500 ticks after the start, and
  read the tank or the credit before the month ends. Its id differs with the start tick.
- `peeps_fuel win <x,y>` opens the depot or hangar window there for a shot.
- `peeps_fuel credit [<industry> <company> [MWh]]` lists, prints or sets power credits, `price [factor | buckets
  <supply L> <burn L> | month]` prints or moves the market, and `mix <company>` gives each of the company's trains in
  a depot an engine of the other kind. On the standing save PeepsAI runs electric trams (company 2) and trains
  (company 3) and no diesel train. A `peeps_trainline` train plus `mix` makes a train that burns both. A train only
  visits a depot when sent (`peeps_wear depot`, which stops it there, then `peeps_wear stop` to start it again).
- `peeps_fuel coal [update]` lists each station by a power station, whether it takes coal and whether a credit holds
  that. On the standing save station 207 (company 4) sits by power station 673, whose coal intake `peeps_setstock 673 0
  100 shut` closes.
