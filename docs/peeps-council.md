# Town councils (code)

The code behind [council-first-wishes.md](design/council-first-wishes.md): `src/peeps/peep_council.{h,cpp}`. Read
before changing a council kind, its counters or the review.

## Data

- `PeepWorld::councils` (`PeepCouncils`) holds the items, sorted by town, and the month's counters the reviews read:
  trucks into each old centre, freight delivered to each trucks town, pickups and minutes waited for each waits town,
  pickups at every station while any town holds a stop item. Saved in `PEEP`
  ([peeps-save.md](peeps-save.md)).
- `PeepCouncils::earned` keeps each company's pay from each town's last review and `CouncilItem::earned` its pay per item, for the
  windows' Earned columns. The town's sum is kept apart, since an item that ends at the review is erased with its pay.
- Stop pickups are keyed by station, not town, since a stop that reaches a cell's homes may belong to the next town.
  They clear once a month in `EndPeepCouncilMonth`, after every town's review, and when the station is deleted.
- `town_kinds` holds a bit per kind for each town. It is rebuilt from the items whenever they change and on load. The event hooks check it first, so a town
  holding no item of the kind costs one lookup. `held_kinds` holds the bits any town holds, for hooks that do not
  know the town yet.
- The old centre is a `TownZoneKind::OldCentre` zone in `_town_zones`, saved by `GRNS`. It stays out of
  `_town_zone_tiles`, so growth, house picks and district names never see it. `_old_centre_bits` in `peep_zone.cpp`
  holds a bit per tile, rebuilt by `AddTownZone`.

## Review

- `ReviewPeepCouncil` runs for each town in `TownsMonthlyLoop`. It gives the old centre, reviews each item, erases
  ended ones, raises at most one new one, books the pay per company as `ExpensesType::CouncilPayments`, then clears
  the town's counters. Every figure reads the month just ended through `PeepLastMonthTicks`.
- `ItemEnds` tells an item that ran its course (`Over`) from one given up (`GivenUp`): a stop or workers item after 12
  unmet reviews in a row (`COUNCIL_GIVE_UP_MONTHS`), a train item withdrawn after 6 unmet months with a low score.
- A want the council gave up rests in `PeepCouncils::rests`, keyed by town, kind and subject (`CouncilWantSubject`: the named
  town, the industry, or the cell packed in 16 bits), for `COUNCIL_REST_MONTHS` reviews. `AgeRests` counts each down
  at the town's review before the items, so the want can come back at the 12th review after it was given up.
- `StopTarget`, `TrainCandidate` and `WorkersCandidate` skip a resting subject, so the town can raise the same kind for
  another subject at once. A forced test raise with a subject ignores rests.
- A town under 300 residents has no council: its review drops the items, rests and counters it holds.
- The budget is base money times `_economy.inflation_prices >> 16`. Fees book as negative pay in the same row.
- `CouncilItem::figure` and `figure_of` hold the Now pair, set by the kind's `Fill*Figure` at the raise and at each
  review. For a stop item, `figure` is a `StopState`. A raised waits item reads the faded town wait.
- `ItemWorth` is the one Worth: the review's pay, both windows' Pays text and the list's Worth sort and sums read it.

## Hooks

- Train riders: `OnPeepCouncilAlighted` at `CargoDelivery` and `CargoTransfer`, for a company's train only. A cargo
  packet knows its trip's first station, not where the peep boarded this train, so a rider counts when the trip's
  first station serves one of the item's two towns and the station they leave the train at serves the other, and the
  two stations lie at least half as far apart as the town centres (`SpansTownPair`). Without that test, a ride inside
  one town to a stop whose walk zone reaches a few homes of the next town would count.
  `ServedTowns` gives the towns whose houses or item centres a station's walk zone reaches. It is kept for one
  game tick (`_scaled_tick_counter`), since one train sets down many packets at once. `_tick_counter` would keep it
  for a whole day, and a joining client would read the map fresh where the server read its memo.
- A train leg that ends in the trip's end town as a change of vehicles sets `CargoPacket::council_counted`, saved with
  the packet. A flagged packet counts nothing, so a second train leg there is not a second rider. The flag takes part
  in packet merging, and a split packet copies it.
- Workers: `OnPeepCouncilWorkerArrived` where `OnPeepCargoDelivered` delivers a work ride at its last stop.
- Waits and stop pickups: `OnPeepCouncilBoarding` at the end of `OnPeepCargoPickedUp`. It counts unmeasured waits only, as the moods do.
- Freight: `OnPeepCouncilFreight` in `DeliverGoods`, counted in raw units, mail and passengers aside, for each town
  with a house in the station's catchment (`FreightTowns`, `Station::catchment_tiles`) that holds a trucks item. A
  truck stop has no walk zone, so the walk zone cannot decide it. The list is kept for one game tick beside
  `ServedTowns`.
- Trucks and buses: `OnPeepCouncilRoadEntered` at the road vehicle tile entry and at a tunnel or bridge exit. It tests
  the bit for the new tile before anything else. A front `IsBus` vehicle goes to `SeeBus` on any old centre tile
  (Rules, Clean old centre). A truck counts only when the old tile is outside. A truck is a front road vehicle that is
  not a bus or a tram and carries a cargo other than passengers or mail.
- `ForgetCouncilTown` drops items and rests a town holds or names, `ForgetCouncilStation` a deleted station's pickups
  and served towns, `ForgetCouncilIndustry` its workers item and rests, and
  `ForgetCouncilCompany` hands counters and riders to a successor or drops them.

## Rules

The code behind [council-rules.md](design/council-rules.md): quiet nights, barriers and stopping trains, beside
trucks and the clean old centre. `IsCouncilRule` lists all five, so none is tendered and each can be lobbied within
its size.

- Near homes: `PeepCouncils::near_homes` holds a bit per tile with a house tile within `NEAR_HOMES_TILES` (2). It is
  never saved. `OnPeepCouncilHouseTile` sets the 5 by 5 square when `ClearMakeHouseTile` makes a house and recomputes
  it when `DoClearTownHouseHelper` clears one. `AfterLoadPeeps` rebuilds it, and so does the first house after
  `ClearPeeps`. `check_caches` compares it with a rebuild (`StaleCouncilNearHomes`). A near tile's town is the town of
  its nearest house, the first found on a tie (`NearHomesTown`).
- Counts per town and company in `PeepCouncils`: `events` (night and day), `passes` and `stops`. They cover every
  town, since the figures raise the rules. `ClearTownCounters` clears them at the town's review.
- `OnPeepCouncilTrainEntered` runs where a train's front enters a tile in `TrainController` and at a tunnel or bridge
  exit, with the entry head as the tile it came from. It tests the near homes bits of the new tile and the old one
  before anything else. A train with a passenger part counts a pass, any other train a noise event.
- `OnPeepCouncilLanding` in `AircraftLandAirplane` and at a helicopter's touchdown counts a noise event for
  `AirportHeardBy` (`station_cmd.cpp`): the airport's nearest town, while its distance over the tolerance step is
  below the airport's noise level. Farther out the noise rules floor the noise at 1, which is not counted as heard.
  Night is 23:00 to 6:00 by `PeepClockMinute`.
- `OnPeepCouncilTrainStop` in `Vehicle::BeginLoading` counts a stop for a company's passenger train in each town
  `ServedTowns` gives, and in the station's own town when its walk zone holds the centre.
- `PeepCouncils::crossings` keeps a record for each level crossing barred near homes: the road tile's town, the rail
  owner, this month's barred ticks and the running bar's start. `OnPeepCouncilCrossingBarred` follows both writes of
  the barred bit in `train_cmd.cpp`. `OnPeepCouncilCrossingChanged` in the rail and road removal drops a record whose
  tile is no longer a crossing, and the review drops any other. A record stays after its bars end, with no barred
  time, so the map still rings the crossing.
- At the review a running bar carries its time and starts again from now. Barred ticks over `PeepLastMonthTicks` give
  minutes an hour. A broken barriers rule charges each crossing over its limit to its rail owner.
- `CouncilItem::idle_months` counts reviews with no pass. A stopping trains item ends at 12, even while held.
- `CouncilTarget::rings` holds the areas each rule outlines one by one: the airports the town hears, its crossings, or
  the train stations whose walk zone reaches its homes or centre. `TrainStationsReaching` reads the zones, never the
  `ServedTowns` memo, since a window asks.
- `ForgetCouncilCompany` hands the counts and the crossing owners to the successor, or drops them.
  `ForgetCouncilTown` drops the town's crossings.

### Clean old centre

The code behind [council-clean-centre.md](design/council-clean-centre.md).

- A town counts bus days from 9,000 residents (`CLEAN_COUNT_RESIDENTS`, a tenth under the rule's size) or while it
  holds the rule (`CountsBusDays`). `OldCentreOn` scans `_old_centres`, the old centre zones alone.
- `SeeBus` puts a front `IsBus` vehicle that is not a company van into `PeepCouncils::buses_seen`, the (town,
  vehicle) pairs seen today, on any old centre tile, so a bus leaving a depot inside or still inside at midnight
  counts. Each pair keeps its class from the first sighting, clean for a tram or an `IsPeepBatteryVehicle` bus.
- `ClosePeepCouncilDay` runs at each peep midnight. It adds a day to `centre_days` for every counting town, adds each
  seen pair to `bus_days` by its class, then clears the pairs. Bus days count only beside a closed day, since a
  month holds 3 to 5 peep midnights and the figure is whole bus days over whole days.
- `ClearTownCounters` clears `bus_days` and `centre_days` at the town's review. `ForgetCouncilTown` drops the town's
  days and seen pairs. `ForgetCouncilCompany` adds a company's days to its successor. `OnPeepVehicleDeleted` calls
  `ForgetCouncilBus` to drop a sold bus's pairs, so a new bus reusing its index counts its own day.
  `OnPeepVehicleReplaced` calls `MoveCouncilBus` to hand them to the autoreplacement with their class, so a diesel
  bus replaced by a battery one before midnight still counts its diesel day.
- `BatteryBusOnSale` is true while some company can buy an enabled passenger road engine, not a tram, whose
  `PeepEngineBurnsPower` is true. A natural raise and `LobbyRefusal` need it. A console raise does not.
- The limit is 2 diesel buses a day plus 1 per 5,000 residents, stored in `wanted` at the raise. `ReviewClean` keeps
  the rule while the diesel bus days are at most `wanted` times the town's closed days (`CentreDays`, at least 1),
  and pays it by clean days (`PayByShare`). A broken rule's fee is `worth * over / limit` over the same days, split by
  diesel days. With no clean days, nobody is paid. Now is the diesel days over the closed days, rounded up. A month
  that closed no day gives no verdict, which happens only from day length 20 down.

## Rivalry

The code behind [council-rivalry.md](design/council-rivalry.md), in `peep_council.cpp` with its commands in
`peep_council_cmd.h`.

- `CouncilItem` keeps the open tender (`bids`, each lower than the one before, and `tender_close`), the hold
  (`holder`, `held_sum`, `held_months`, `short_months`) and the bonus year (`former`, `bonus_months`). A bid is in the
  wish's own unit: base money a month, or hundredths of base money a rider for a train or workers.
- `CmdCouncilBid` and `CmdCouncilLobby` check every rule on the server through `CouncilMayBid` and `LobbyRefusal`,
  the read functions the windows use too, so a window never offers what the command refuses.
- `CloseDueCouncilTenders` runs each economy day from `OnNewEconomyDay` and hands each due item to its last bid.
  `ShiftPeepDates` (`peep.cpp`) runs beside each `ShiftVehicleDates` call (date cheat, year wrap, scenario start
  year, the wallclock setting) and moves every day peeps code stores: the close and bid dates through
  `ShiftPeepCouncilDates`, the depot refusal days through `ShiftDepotRefusalDates` and the fuel tanks' month keys
  through `ShiftPeepFuelTankDates`. A new stored day joins it.
- Each kind's `Review*` writes into the item's own pay map and pays only the holder while held. `ReviewHold` then
  counts the short run and the takeover, and `PayBonus` adds the quarter in the bonus year, before the item's pay
  joins the town's. `IsShielded` keeps an item in tender, held or in its bonus year from ending by age or unmet months.
- `PeepCouncils::lobby_rests` keeps the reviews left before a town may be lobbied again. It never names the company,
  so no client or window can read who lobbied. A lobbied trucks rule is a plain item, raised by `AddItem` with the
  usual news.
- `ForgetCouncilCompany` drops a gone company's bids and hold and never hands them to the successor.
- Read functions for the windows: `CouncilItemTenderState`, `CouncilPaysNow`, `CouncilMayBid` (the least and most a
  company may bid, else the refusal), `CouncilLobbyOptions` (each rule with its price, else the refusal) and
  `CouncilLobbyRest`. `CouncilBidText` in `peep_council_gui.cpp` writes a bid in the shown currency.
- `CmdCouncilSponsor` finds the site with `FindSponsoredZone` (`peep_zone.cpp`), which only reads, in the test run,
  and lays it with `LaySponsoredZone` in the execute run, which takes the same first site. Both go through
  `FindZoneSiteFrom`, the search the town's own zone steps use. `PeepCouncils::sponsors` keeps one record a site paid for,
  with its area and the reviews left in its rating lift. A record whose lift ran out stays, so land information still
  names the company through `CouncilSponsorOn` in `GetTileDesc` (`landscape.cpp`).
- `AgeSponsorships` counts the lift down at the top of `ReviewPeepCouncil`, before the small town return, so it needs
  no `ShiftPeepDates` entry. `PeepRatingAim` (`peep_mood.cpp`) adds `CouncilSponsorLift` to the active and idle
  station aims only. `ForgetCouncilTown` and `ForgetCouncilCompany` drop the records, and no successor takes one.
- Councils news writes a company's name as it reads that day (`NewsCompanyName`), never `{COMPANY}`, since the item
  outlives a company that goes and would then read with no name.
- Read functions for step 3: `CouncilSponsorOptions` (each site with its price, else the refusal, and the plot it
  would take), `CouncilSponsorshipsOf` (a town's records with company and months left) and `CouncilSponsorLift`.

## Windows

- `peep_council_gui.cpp` holds the council window, which took the local authority window's class and number, and the
  row texts and widths the Councils list shares. `peep_council_list_gui.cpp` holds the list, opened from the toolbar
  entry and hotkey the Subsidies window had. Layout rules are in [ui/council-window.md](ui/council-window.md).
- `CouncilItemTarget` gives an item's map target. The outline is one GUI-only target in `peep_council_gui.cpp`, owned
  by the window that set it, drawn by `ViewportDrawCouncilTarget` in `viewport.cpp` below `ZoomLevel::DrawMap`.
  `RefreshCouncilHover` drops it when its item goes and moves it when the target changes, such as an industry's
  tiles. Each window's rebuild and hundredth tick call it.
- `_council_centre_targets` lists the old centres drawn under the hover outline. In a game, while `SetObjectToPlace`
  holds the dynamite, it lists every one. Otherwise it lists the centres of the towns holding a kind some window asks
  for in its mask (`SetCouncilCentreAsker`). A road toolbar asks for trucks and clean centres, a tram toolbar for clean
  centres, and an orders window for what `CouncilOrdersCentreKinds` gives its vehicle, trucks for a truck and clean
  centres for a bus. Zone and item changes call `RefreshCouncilCentreOutline`. The game never reads the list or the
  tool flag.
- `CompanyHouseRemovalCost` in `peep_zone.cpp` raises a house's removal cost for a valid company when any of its tiles
  is in an old centre. `ClearTile_Town` and the corridor's buy and estimate call it.
- Every window showing items rebuilds when `CouncilItemsChanged` invalidates it (the town's council window, the
  Councils list and the town's tender windows), when `RebuildCouncilTownKinds` does, and on its hundredth tick for
  the figures a review changes in place. A tender window closes when its item goes.
- `peep_council_tender_gui.cpp` holds the tender window, `WindowClass::CouncilTender` numbered town times
  `COUNCIL_KINDS` plus kind. `CouncilPaysCellOf` gives the Pays text and colour both windows draw for an item's
  tender state, and `CouncilPaysStateWidth` the room its longest state takes. Layout is in
  [ui/council-rivalry.md](ui/council-rivalry.md) Built.
- The council window's lobby and sponsor rows come from `CouncilLobbyOptions` and `CouncilSponsorOptions`, kept on the
  window. A pick posts the command. `Window::OnDropdownHover`, called from `dropdown.cpp`'s mouse loop, sets the
  hover outline to a row's target through `SetCouncilHoverArea`: `OldCentreToCome` (`peep_zone.cpp`), or the site's
  plot. The window redoes the rows on invalidate, not on the hundredth tick, since a site's row searches for its plot.
  `SetLocalCompany` invalidates council and tender windows, whose offers and bid range are the local company's.
- Tender news carries `CouncilTenderNewsData`, whose `NewsAllocatedData::OnClick` opens the tender window from a click
  on the news. `GetStatusText` reads company news data through `dynamic_cast`, since news data is no longer only that.
