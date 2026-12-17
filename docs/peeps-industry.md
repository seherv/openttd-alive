# Peeps code: industry crews, power and freight

The peeps code reference for workplaces and crews, power stations, and freight share and unload orders. The other
subsystems are in [peeps-code.md](peeps-code.md). The rules a new code path must keep. Read a
subsystem's section before changing its code. The design behind each lives in the DESIGN.md section named.

## Workplaces and crews (DESIGN.md Industry workers)

- Every industry has a `PeepCrew` in `crews` (saved), keyed by its work tile, and every industry tile but a boat ground's accepts passengers (below). Jobs are saved, not recomputed on load, since they follow rates only at each peep midnight and a joining client must match between steps.
- A vanilla oil rig tile with another below it becomes the dock station, so `IndustryWorkTile` never picks one.
  `IsPeepCrewTile` repeats that rule, so change both together. A crew on a station tile moves in a joining client's load
  but not the server's, a desync. `FitCrewTile` moves one an older build left there, from map state alone.
- Stock is the vanilla `Industry::AcceptedCargo::waiting`, so deliveries call `OnPeepIndustryDelivery` and `TriggerIndustryProduction` leaves it alone. `TakesStock` skips sets with their own production callbacks.
- Deliveries stop at `PeepIndustryRoom`, so no stock passes its room or 16 bits. Opening or closing an intake updates `stations_near` acceptance at once. `PeepIndustryRefusals` feeds both `AddAcceptedCargo_Industry` and `IndustryTemporarilyRefusesCargo`.
- `MakePeepIndustryGoods` makes each cargo's table amount a peep day times the crew's output.
- Today's crew (`PeepCrewToday`) is yesterday's turnout plus today's first shifts of new workers (`PeepCrew::firsts`),
  or today's shifts once they pass that. Output, wanted contractors, the shortage cause and the window's Workers row
  all read it, and `CountShift` reruns `CrewOutput` on each shift that raises it, so a growing crew counts each arrival
  at once and a shrinking one only from midnight (DESIGN.md Jobs found online).
- Contractors cover workers who stay away, never a shut day. On a day the staff rest (`CrewRestsOn`: a school
  outside school days, the other office week stores at the weekend) none count, and the midnight step
  (`MoveContractors`) calls none and sends none away.
- A new link hires at once. `CollectNewLinkStations` (peep_plan.cpp) lists the ends of the links the reach groups
  miss, at pass start and every `REACH_LINK_CHECK_TICKS`. After the relabel, `HireNearNewLinks` (peep_trip.cpp) takes
  the homes in those stations' walk zones into their groups' industries with openings. `PopulatePeeps` labels the
  groups, so links running when peeps settle are not new.
- `MaybeSwitchToIndustry` gives each day worker with a house or store job a 1 in `INDUSTRY_SWITCH_DAYS` chance a day
  to move to an open industry job in reach. Company staff never move (user, 2026-11-16).
- A built industry other than a store waits in `PeepWorld::new_industries` (saved) for the next check, since walk
  zones are stale inside its build. `HireForNewIndustries` takes the homes within `PEEP_WALK_TILES` of it and those
  in the walk zones of its reach groups' stations, nearest stop first up to `NEW_INDUSTRY_HOMES`, since one network can
  join most towns.
- Both hire through `HireFromHomes`: job seekers, then day workers at home with a house or store job, never company staff
  (`IsPeepCompanyWorkplace`), each taking the job its morning look would, until the openings are filled. A peep away on a trip or stranded is skipped,
  since it could reach neither home nor the job. `StartNewJob` gives a peep at home on a
  workday between 06:00 and 13:00 the Retry purpose, so it looks for its way in within 30 minutes, then hourly, since
  the plan routes a new line about a peep hour after it starts. One due to leave for work goes at its next departure.
- `Peep::starting` marks a worker hired and not yet in, until `StartShift` counts its first shift. `AfterLoadPeeps`
  keeps it through `AssignJob`, which sets it. The window's open row splits the open shifts: those no hired worker
  holds (`PeepCrewUnseated`) with the shortage cause, those hired and at home, and those hired and not in yet
  (`PeepCrewStarting`). Those at home read "missed their ride" when every one did (`PeepCrewMissedRides`), else "didn't
  come to work today", which also holds holidays and workers home late from an outing. A platform hires two
  rota slots a job, so its unheld count is today's empty slots on duty (`PeepPlatformEmptyOnDuty`), not its jobs less its hires.

## Crews that work from boats (DESIGN.md Sea industries)

- `IsPeepBoatCrewType` marks a type built on water that takes nothing and makes cargo: the fishing grounds and the
  sand bank.
  Nobody is hired there, since `PeepCrewHiredJobs` is 0 and its workplace offers no jobs. Its tiles accept no
  passengers, the set's oil rig platform tiles included. It works by day only.
- A ship records the ground and station of the fresh catch it loads (`Ship::catch_industry`, `catch_station`) and
  that it loaded today (`catch_today`), all saved. `NotePickup` calls `OnPeepCatchPickedUp` under the
  `PeepPickupScope`, which carries the loading front vehicle. At a dock serving two grounds a ship keeps the ground it
  has, so its crew never flips between them packet by packet. Only ships count: a truck or train loading a ground's
  fish from a shore station leaves it to contractors. Autoreplace carries the record to the new ship.
- A ship's first load of a day adds its crew (`PeepCrewNeed`, the crew a running ship needs aboard) to the ground's
  `shifts`, capped at its jobs, so a new ship counts at once and `firsts` stays 0. At peep midnight
  `CloseBoatShifts` counts the ships that loaded today or still pass `WorksCatch`, and that becomes the turnout. A
  ship passes when it runs, is not stopped or in a depot, and has an order that still loads its cargo at that station,
  which still serves the ground. So a working ship counts every day between loads, a line ship resting in a depot
  overnight included, and a broken-down one still counts.
- Jobs are the `CREW_FIGURES` row unscaled by rate, one boat's crew: a Cape Spear Trawler's 3 at a fishing ground, a
  Zeeland Hopper Dredger's 4 at a sand bank. A row marked `at_sea` matches only a type built on water, so a sand bank
  never takes the sand pit's 20, and a new sea type needs only its own row (without one it gets
  `CREW_UNKNOWN_JOBS`). The shortage cause is `NoBoats`, which the council never reads as a transport fault.
- A new pickup path opens a `PeepPickupScope` with its front vehicle, or its ships never start on a ground. A new way
  for a ship to stop working without a status or order change (a new kind of halt) goes in `WorksCatch`. Code that
  frees an industry index clears the ships' records first, as `OnPeepIndustryRemoved` does before its crew check.
  Nothing at a boat ground may raise `firsts` past `shifts`, which a load rejects.

## Offshore platforms (DESIGN.md Sea industries)

- `IsPeepPlatformType` marks a type built on water that takes cargo and makes oil: the offshore platform, which takes
  bread, dairy, meat, vegetables and steel. Its tiles accept no passengers, like a boat crew type's.
- Its jobs come from its own `at_sea` oil row: 24 whatever its rate, fixed like a boat crew type's. Its crew boats are
  in [peeps-vans.md](peeps-vans.md) Crew boats.
- Rota (`PeepPlatform`, `peep_crewboat.cpp`): two slots for each job, slot s on berth s / 2. A berth's 28-day cycle
  starts berth x 14 / 24 days later than the first. Crew 0 is aboard for its first 14 days and crew 1 for the rest.
  `OpenPeepPlatformDay` at midnight finds the base, keeps its dock and owner, and sizes the slots. `PeepPlatformDutyOf`
  gives no dock once that dock is gone or another company owns its index. `PeepCrewHiredJobs` is twice the jobs with a
  base and 0 without, so a lost base lets every worker go. `ClosePeepPlatformDay` empties the slots of those gone and
  hires into open jobs through `HirePeepPlatformCrew`. It hires homes in the crew dock's walk zone or within a walk of
  it, then homes near stations its reach group joins, each with a walk or ride to the dock. Seekers come first, then
  day workers leaving a house or store job. It seats new workers in the lowest open slots by index and sets the shifts
  to the crew aboard.
- Peep flow, purpose `Platform`, all `AtWork` with a place, so no new state and no off-wheel peep:
  - On duty at home, `DepartForPlatform` heads for the crew dock found at midnight, at `PeepCrewDockTile`, its lowest
    land or quay tile, since the sign tile `xy` may no longer be part of it. Hiring and landing use it too. Boarding
    takes crew on any tile of the dock, so a dock rebuilt after they set out still boards them. Off duty, or once that
    dock is gone, it has the day off. With no way there it skips the day and quits after 5 skipped days, as any
    worker. On arrival it waits at the dock until 11:30, then goes home and tries again the next morning.
  - Aboard the boat it keeps its place and wakes hourly. On the platform its place is the crew tile and it wakes at
    07:00. If no boat came by the day after its stay ended, or its job is gone, a standby vessel brings it home
    at once (`PlatformCrewHomeAtOnce`). The same happens to riders of a boat retired or deleted away from the dock.
- Turnout counts the crew aboard. The shifts start each day at the count aboard and follow each change. With no base
  the shortage cause is `NoCrewBoat`, which the council never reads as a transport fault. Otherwise it is
  `FewWorkers`. Its window shows the crew aboard, the hired count and the contractors.
- Food (`peep_crew.cpp`): bread, dairy, meat and vegetables (`IsPlatformFood`). At midnight `EatPeepPlatformFood` draws
  a townsperson's day of all four foods (`PeepFoodGramsPerHead`, about 1.15 kg) per person aboard, in whole units from
  the food held most by weight. Grams short of a unit carry in `food_owed`. Each food's room is 14 days of the full
  crew's eating (`PlatformRoom`, about 4 units for 24 jobs), and it never spoils (`StockSpoils`).
  `WorkPeepIndustryStock` skips platforms. `CountGroceryShoppers` and `FindFarShoppers` leave crew aboard out of
  their home's count (`ResidentsAshore`). `SetWareUse` leaves them out of their town's meal use (`TownCrewAboard`).
  The town's groceries and eateries do not also feed them.
- Hunger: with no food left, `hungry_from` holds that peep day. `SlotAboardToday` then puts nobody on duty and counts
  the days off from it, so the crew aboard leaves on the next boat, or a standby vessel after a day, and nobody goes
  out. Contractors work it at a quarter. The shortage cause is `NoFood`, one window line. Food in stock at midnight ends
  it.
- Need (`PlatformNeed`): a food asks the full crew's draw less the other foods' delivery paces, so the planner sees
  what the crew eats. The fuel asks a day's drilling. With a crew boat base the window shows the full crew's draw once, on
  its Requires line (`PeepPlatformFoodDraw`), and each food line only its stock and deliveries
  (`PeepStockView::crew_food`).
- Fuel (DESIGN.md Sea industries, Round 8): `PLATFORM_DRILLING` names the one input that is not food, `PETR`. The accept
  lists in offshore_platform.pnml and industries.pnml must match it. At midnight `DrillPeepPlatformWells` burns 1 t, in
  units by the cargo's weight, when the stock holds that much. It burns whether crew or contractors work the platform.
  After a burn `PeepPlatform::field`, in 10,000ths, rises by 96 a day up to full. With no burn it falls by 32 a day to
  half. `PeepDailyProduction` scales a platform's output by it, so the window, planner and store follow, and
  `PeepRateForDay` divides by it, so the production edit box gives the amount typed. Its room is 14
  days of drilling. The window adds one line while the field is below full or falling (`PeepPlatformFieldTrend`).
  `peeps_platform <industry> field <n>` sets it for tests.

## Fish farms (DESIGN.md Sea industries)

- `IsPeepFishFarmType` marks a type built on water that takes cargo and makes fish: the fish farm, fed grain or slop. Its
  `CREW_FIGURES` row has 6 jobs and matches on the first cargo taken too, so it never takes the fishing grounds'.
- Its work tile is the shore base (`PeepFishFarmBaseTile`), so its crew is hired and commutes like any job. A worker
  leaves home in the hour before 06:45 (`NextWorkboatDeparture`). Its shift counts only once the farm's workboat
  drops it at the pens. Until then `PeepOnWorkboatShift` holds the worker, who looks again every 15 peep minutes. The workboat is in
  [peeps-vans.md](peeps-vans.md) Fish farm workboats.
- With no water way from the landing by the shore base to the pens' mooring (`PeepWorkboatReaches`), nobody is hired
  and contractors work it at a quarter. The shortage cause is `NoWorkboatWay`.
- Fish leaves from the farm's own dock, laid as two of the engine's oil rig tiles (tile 24), as at the sand bank. Like any linked producer it makes
  no fish while nobody in its network buys fish.

## Shift plants (DESIGN.md Industry shifts)

- `PeepIndustryHoursOf(type)` (peep_internal.h) is the one read of a type's hours: `Day`, `TwoShifts` or
  `RoundTheClock`, from the `peeps/two_shifts` and `peeps/round_the_clock` badges. Stores never take one.
- `FitCrewRoster` rosters a shift plant's crew on its work tile through `PeepPostRoster` with the jobs as heads, at
  `StartCrew` and each `UpdateCrews`, and closes a roster the type no longer gets or a 1-job crew, too small for a duty a day. `IsPeepShiftPlantTile` lets
  `AfterLoadPeepRosters` and `PeepRostersOff` keep and check those rosters beside the company sites'.
- `PeepCrewDayShifts` is the day's duties of a roster plant, else the jobs. Output, wanted contractors, the Workers
  row and `PeepIndustryShortage` divide by it, so turnout is shifts worked over shifts rostered. `PeepCrewShifts`
  gives the row its shifts.
- `OnPeepIndustryRemoved` closes the roster before the workers go, so each leaving moves no rota.
- A duty at a plant (`IsPlantDuty` in peep_trip.cpp, any roster duty on an industry tile) is not the employer's,
  the 22:00 one included (user, 2026-12-03): `FindDutyWay` sets `skips` without a served ride there or home at the
  duty's end, `SkipDuty` stays home, and `CoveredByEmployer` leaves its failed rides to the worker.
- A skipped or failed duty stays in its seat with no place, so `DepartForDuty` waits it out and a rota change
  before its start plans it no second time. The seat keeps it past its end
  ([peeps-company-jobs.md](peeps-company-jobs.md)).
- A plant needs as many slots as jobs, so on a drop `UpdateCrews` lets go the workers seated past the jobs and hires
  into the gaps, else the team would rest more than its rota says. It returns the plant rosters' digest for the checksum.
- A given-up duty counts unfilled in `DutyFilled`, so the window's fill drops with skips. `ReleasePeepRoster` closes a
  plant's roster and wakes its waiting workers as day workers.
- `PeepIndustryWorksNights` is true for night jobs or a roster duty starting at night, which lights the plant.
- `peeps_info`'s rosters line counts plant duties skipped (those before noon apart).

## Power (DESIGN.md Building materials and power)

- `UpdatePeepPower` runs at each peep midnight before `UpdateCrews`. Every resident burns coal. `SplitPowerWant`
  (peep_power_pass.h, no map reads) splits each town's want over its stations by the coal in their pools
  (`PeepCurrentCoalPools`), towns with fewer stations first, the rest to the nearest. A town and station share one
  entry, its `wanted` the sum of both parts.
- `HandOutPower` gives the growth part, then the founding part past the growth's keep, both capped by the crew, then
  an uncapped sweep. A short crew reads as towns waiting for power (`PeepTownPowerShortOfCrew` picks the row, the
  shortfall line and the news). The company power credit is not capped.
- `TownPower::need` (saved) is the whole town's, and `PeepTownGrowthPower` takes `PowerNeedOf(peep_founding)` off it
  for the growth's need. `TownPower::growth_got` (saved) is what the growth part got. `PeepTownPowerShare` and
  `PeepTownShedsForPower` read the two.
- Every town a station lists is in `town_power`: the pass writes both, and a deleted town leaves both. The loader
  and `PeepPowerOff` refuse an entry without one.
- Only the pass drains a power station, since `WorkPeepIndustryStock` skips them. `power_stations` and `town_power` are saved and digested.
- A closed station's coal stays with its towns until the next pass (`TownPower::closed`), so a town another station powers loses no home.
- `MoveIntakes` never closes a power station's intake at or under half its room, since the room follows its towns, not its delivery pace.
- `ForEachTownPowerStation` is the one rule for the stations a town draws from: those within 128 tiles, else the nearest at any distance. The pass, the growth share, the news and the town window all read it.
- `GeneratePeepPowerStations` runs in `_GenerateWorld` after `GenerateIndustries`, never in the scenario editor, and resets `_industry_builder` once it builds, since the game's own new industries aim at the count map generation left.
- `TownViewWindow` draws the town window's Power row from `PeepTownPowerLines` (peep_gui.cpp). It names
  `PeepTownPowerFeeder`, the station that gave the town the most coal at the last pass (`PeepPowerTown::burned`), the
  nearer on a tie, or the nearest while none gave any, with the whole town's share from `PeepTownPower`. A click and
  the tooltip follow the same station.

## Freight share, unload orders and room (DESIGN.md Cargodist share slice)

- `GatherFreightWants` copies takers' wants at spawn (saved in LGRJ). Freight refused at its destination becomes undirected in `Stage`, `UndirectRefused` or `RouteUnrouted`.
- Freight that only closed intakes turn away waits aboard unless the plan routes it on (`PeepIntakesWithhold`). Only the
  catchment scan with `_peep_intake_scan` finds a feeder, since the tiles of an industry with a closed intake can fail to reach 8/8 alone. A
  station that stopped taking a cargo for another reason keeps the vanilla unload.
- `Stage` stages for delivery only what fits (`StationCargoRoom`), `CargoDelivery` pays only what `DeliverGoods` took, and `KeepUndelivered` keeps the rest aboard, so freight is never thrown away.
- Acceptance news runs only on the station owner's client, so `SendPeepWaitingNews` must only read state.

## Asked, need and the shared stop (DESIGN.md One demand rule)

- `PeepLinkRate::asked` per produced slot is what the buyers ask, written only by `UpdatePeepLinkedRates`.
  `PlanStock` (peep_crew.cpp) turns it into each input's `StockPlan`: flow, target (`PeepStockDays` of flow, a
  platform `PLATFORM_STORE_DAYS`), room and need. Need, room, want, intake, low stock (`IsPeepTakerLow`) and the
  window all read it. `WorkLimit` holds both the need (`LimitPace`) and the key pass's capacity (`PeepInputCapacity`).
- `PeepIndustryNeed` is the one need a peep day: a store's shelf use (`PeepShelfNeed`, rounded up to one
  `PEEP_PACE_ONE` part, since a need of 0 would tell every supplier to make nothing), a power station's
  `PeepPowerWanted`, a stock-keeping factory's plan need. Delivery, the industry window and the station window
  rows all read it. A fuel tank's and a credit's need is `PeepRefillNeed`, its flow moved a quarter a day (`PeepFlowAfterDay`).
- `DeliverGoodsToIndustry` is the one delivery rule; JGR's `station_delivery_mode` stays in the save and settings file
  but nothing reads it. `SplitAtStop` gives stores `PeepStockDays` of own use, then `SplitDelivery` splits by need
  over the industries and one taker for the tanks and credits up to target, then those top up to full. A full
  taker's share goes round again. A remainder under a unit each goes by chance in proportion to the fractions, from
  `_random`, since unloading delivers a packet at a time and the largest fractions would win every unit.
- `PeepWorld::takers_off` holds the switched off takers, by station, cargo and industry. `ForAcceptingIndustries` skips
  them, so delivery, `StationCargoRoom` and `StationCargoWant` agree. Station and industry removal clear their entries.
  `CmdSetStationTaker` (`peep_orders.cpp`) changes one, the station owner only. The ask drops to `PEEP_WANT_LEAST`
  only when every taker not barred by an exclusive supplier is off, and the holding status never names an off taker.
- The station window rows cover freight only, for a cargo two or more industries take, or one taker switched off, so
  a lone off taker can be switched back on.

## Linked production (DESIGN.md Linked production)

- `UpdatePeepLinkedRates` (peep_crew.cpp) runs for the whole map once a peep hour, when `_scaled_tick_counter %
  PEEP_TICKS_PER_HOUR` is 0, from `OnTick_IndustryHours`. `PeepLinkedSurvey` (peep_linked.cpp) sums each cargo link
  graph's need and supply, `PeepLinkedRate` gives each product its `PeepLinkRate` in `PeepCrew::linked`: rate in
  65536ths of a unit a peep day, state (`Unset`, `NoStop`, `NoBuyer`, `NoNeed`, `Linked`), `held_back`, `asked`,
  `buyers` and `buyer_kind`. All are saved and feed the state checksum each pass.
- The survey lists industry inputs, fuel tanks and power credits as takers, each once with all its stops, and copies
  each plant's ratios, main input and input capacities into its supplier row. So the key pass (`RunKeyPass`, at most
  `KEY_ROUNDS`) and the split (`SplitPeepLinkedNeed`) read no map, and `peeps_demand test` splits made-up surveys.
- `PeepCoalPoolsOf` turns the survey into one pool per coal supplier that serves a power station: its key, less what
  takers that are neither a plant nor a power input take first. Not saved: `PeepCurrentCoalPools` surveys again
  when its copy is from another tick.
- A taker counts where the stop accepts the cargo or only closed intakes withhold it (`PeepIntakesWithhold`). Off takers
  and exclusive supplier mismatches do not. Houses count through `always_accepted`. A supplier's stop is one
  `StationTakesGoods` passes, so it needs a rating.
- `PeepCanMakeDay` caps a plant's can-make by the stock it holds at the pass. `MakePeepIndustryGoods` makes the
  smaller of the crew's hour and the rate's hour and works the stock too, at the largest share any main
  product's allowance gives. `Unset` makes at the crew's full pace, and an industry with a production callback stays `Unset`.
- `IsPeepProductHeldBack` and `IsPeepIndustryHeldBack` read the saved flag. `UpdateIndustryStatistics` renews
  `last_prod_year` for a held back industry, and smooth `ChangeIndustryProduction` skips a held back product before
  its `Random()` draw and keeps the industry open.
- `PeepIndustryWant` asks `PEEP_WANT_LEAST` for an input whose need is 0.
- By-products (`BYPRODUCT_CARGOS`, only slop) never set a plant's orders or pace, and their capacity follows the main
  product's `asked` ([slop.md](design/slop.md)).

## Hourly flow, whole output and transported (DESIGN.md Freight flow pace)

- `OnTick_IndustryHours` (industry_cmd.cpp, each tick from openttd.cpp) makes, works stock and sends output once a peep
  hour per industry, the one whose index matches `_scaled_tick_counter % PEEP_TICKS_PER_HOUR`. Production callbacks,
  fields, trees, randomisation and sounds stay on the production run, and output a callback makes leaves on the hour.
- `TransportIndustryGoods` sends all of `produced[].waiting` with no 255 cap, so new output code adds to `waiting` and
  never moves cargo to stations itself.
- Output no stop takes goes to the producer store, `ProducedCargo::stored`, one 16-bit count that fills to
  `PeepStoreCap`, 2 days of the crew's pace, and is never trimmed. It pours into the stops in the first hour
  `AnyStationTakesGoods` finds one, in up to 48 hour-sized pieces so each draws its own planned route, with `paced` false
  so the stop's arrivals leave it out of the fill rate ([producer-store.md](design/producer-store.md)). It asks that
  apart, since `MoveGoodsToStation` returns 0 for output several stops took in shares under a unit.
  `IndustryReadyCargo` adds the store to the industry's packets at its stops for the window's ready figure.
- `MoveGoodsToStation` sends an industry's whole output, and ratings only split it between stops and companies. Town
  cargo keeps the rating cut. A neglected stop loses cargo only to `UpdateStationRating`'s waiting truncation.
- Transported counts cargo when a vehicle first takes it from the stop: `CargoLoad` and `CargoReservation` call
  `OnIndustryCargoPickedUp` for a packet whose `source_xy` is still unset. A reservation returned to the stop stays
  counted. Smooth economy reads it.
- An hour that moved cargo runs the industry's cargo animation, or one tile's production frame, in place of the tile
  loop, so the map shows the industry at work hourly.
