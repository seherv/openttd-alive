# Peeps code: towns, homes, trips and needs

The peeps code reference for town growth, houses, demand, leisure, mood, the needs loop, groceries and stores, split from
[peeps-code.md](peeps-code.md), which holds the other subsystems. The rules a new code path must keep. Read a
subsystem's section before changing its code. The design behind each lives in the DESIGN.md section named.

## Town sprawl (DESIGN.md Town sprawl)

- A tile hash, not `Random()`, keeps a plot a garden (`IsTownGardenPlot`). `GrowTown` retries a failed search with `_town_fills_gardens` set, else a boxed-in town stops for good.
- Only `TownTickHandler` starts a satellite (`TryPlantTownSatellite`) or founds a hamlet (`TryFoundHamlet`), so `CmdExpandTown` does neither. A hamlet founds through `FoundTownAndRefresh` with `_generating_world` set. `Town::founder` (saved) names its parent, and `Town::PostDestructor` clears it.
- `StartHamletSearch` lists only towns reaching the hamlet ring, since checking all cost 20-45 ms on a 4096 map.
- Measure with `tools/townsets/sprawl.sh` before changing constants.
- Town streets (DESIGN.md Town streets) keep no saved state. A growth path that lays street road checks `HasPlotBeside`
  and falls back on `TryJoinStreet`. A house site passes `TownLayoutAllowsHouseHere`, which keeps a street's way on
  (`IsStreetWayOn`) free. A planned town that grows no one for `PLANNED_IDLE_STEPS` cuts a side street through its
  house nearest the centre with 3 open tiles behind (`CutBoxedTownStreet`), up to 4 times while each cut adds people,
  since a shore village lines its streets with houses before a thinned side street turns inland. The road command
  clears the house, so a street it refuses keeps the house and the town tries the next house. In play
  (`GrowTownOwnStep`), a town under 5,000 residents is boxed in when its home tries found no plot
  `SLEEPER_NO_PLOT_MISSES` times in a row. The own step draws its garden fill itself, so a filled garden counts as a
  miss. A boxed try looks for a plot with gardens kept, then fills a garden from a random one of its own open street
  ends (`FindOpenStreetEnds`). A filled garden or a cut sets the count back to `SLEEPER_NO_PLOT_MISSES`, and at
  `BOXED_CUT_MISSES` it cuts a street that has room for a house alongside. The cut house's people go to containers
  under a `PeepTownClearing`, and a corridor house is never cut (`peeps_containers cut <town>` runs one cut). The town
  leaves the boxed state after two plots in a row. Main roads (`GrowTownMainRoads`) recompute the neighbours from the town kdtree every time, sorted by distance
  and ID since the tree's order differs after a load, and recompute their ends by a walk of the roads.
- A growth walk (`GrowTownAtRoad`) whose random curve at a street end is blocked goes straight on, and one that steps
  onto another town's road turns back as at a street end. Both used to end the walk, which near a city's centre or
  its neighbours' roads cost up to 6 times the steps.
- Growth on diagonals (DESIGN.md Diagonal roads, step 6): the walk, `CanFollowRoad` and the main road search read a
  piece tile's exits (`RoadExitsFrom`), a pair's only on the carriageway the walk came in by. The search sees a pair
  once per carriageway, and `AddTownRoadBits` refuses a pair. A piece laid by growth takes the growing town's index.
- At a run's open end (`RunGoesOnPiece`) a street lays the next piece 3 times in 4, when the tile after it takes the
  run or meets it, else bends into a grid street. A side street leaves a lone run piece by the 90° stub (`RunStubAt`,
  which shares `RunStubPiece` with `LayTeeStubs`), and a street that reaches a run's side joins it the same way,
  through `AddTownRoadBits` or the partial road step. On the run's last piece or beside a junction it makes a 45° T.
  `StreetMayEnter` refuses any other piece side, and `IsNeighbourRoadTile` counts only a mixed tile's straight, since
  a piece runs parallel to no street. A street tile that points at a piece's side is laid only with its join
  (`JoinRunSides`), and growth lays no piece where a road beside meets its free side (`NoRoadMeetsSides`).
- A corner that turns a street back right after its last turn makes a one-tile stair, so `LayStairAsRun` swaps that
  corner and each alternating corner behind it (up to `STAIR_RUN_MAX`) for the piece on the same edges and lays the
  next piece. A corner with a road that meets its free side stays. A turn back two tiles after a turn goes straight on.
- A main road (`GrowTownMainRoad`) that turns off a plain end right after the tile behind turned the other way swaps
  its new corner and the stair's corners behind for pieces (`LayMainStairAsRun`, which shares `StairToRun` with
  streets). The tile behind may also be a lone run piece, so the run goes on. A 2-tile tread stays, since no 45° piece
  fits it. Level 2 of the map debug logs each run on, stub, 45° side street and stair. `peeps_grow` lists towns under
  their house target, people by house size, and street edges that dead-end at a piece.
- No main road stair from growth (DESIGN.md Diagonal roads, step 6). A stair is what the census counts, a main corner
  with a corner turning back within `STAIR_REACH` (2) tiles, checked on planned bits (`NewStairs`, by
  `FindCornerPartners` in `road_stair.cpp`). A street bit that would make one is refused (`StreetMakesMainStair` in
  `MainRoadTakesStreet`), and a street turning back near a main corner goes straight on or ends. A main road step
  whose tiles or the street path it makes main would leave one is refused (`MainStepMakesStair`), unless
  `LayMainStairAsRun` lays it as a run, and `GrowTownMainRoads` tries the next heading or end.
- A promenade walk (`LayPromenadeWalk`) lays no arm into a piece's open side (`ArmsAtPieceSides`), since growth
  cannot join it there and the arm would dead-end at the piece.

## Houses (DESIGN.md Peeps from houses)

- `peep_house.cpp` splits a house's people into residents and jobs, and `Town::cache.population` counts residents only. Houses take only passengers and mail, since every store is an industry.
- Only `RegisterHouse`, `RegisterIndustryWorkplace` and `UnregisterBuilding` change `buildings`, `workplace_blocks`, `industry_blocks` and `town_homes`, so a new path that adds or removes a building goes through them. Load rebuilds them.
- `PeepWorld::open_jobs` keeps a bit per tile equal to `HasOpenJob()`, so the hiring scans skip the `buildings` lookup. A new write to a building's `jobs` or `workers` calls `SetOpenJob`, and `peeps_check` counts a stale bit as broken.
- A peep riding when its home goes keeps `home == INVALID_TILE` until `TakeRiders` frees it.
- Displaced residents (`peep_displaced.cpp`, [local-authority.md](design/local-authority.md) Built): `OnPeepHouseRemoved`
  moves residents out under `OWNER_TOWN` and displaces them otherwise. A `PeepTownClearing` (town stores, walk
  passages, promenades) displaces the town's own clearing too, with no company charged. Displaced peeps wait with `home
  == INVALID_TILE` until the outermost `PeepDisplaceHold` (each command exec, `ClearTownHouse`, each town's home step)
  ends and puts their containers up.
- A container's places and population are its `PeepWorld::containers` record's occupants, read through
  `PeepHousePlaces` and `PeepHousePopulation`, so the record goes in before `BuildTownHouse`. Rehousing lowers
  occupants, places and the town's population together, and `peeps_check` compares them.
- `RehouseFromContainers` and container take-downs call `ClearTownHouse`, which erases from `buildings`: re-find a
  `PeepBuilding` reference after either.

## Commute pass and demand (DESIGN.md Peep demand)

- `StepCommutePass` state is saved, so a joining client picks up the pass where the server is. `GatherPeepDemand` copies
  commutes and shopping demand at spawn, one entry per node pair, saved in LGRJ. `ForgetPeepStation` (station
  destructor) drops every commute, reach group and table entry for the station.
- Every `REACH_LINK_CHECK_TICKS` the pass relabels reach groups when a passenger link crosses groups
  (`ReachGroupsMissLink`), so a new service counts for the rest of the pass. A lost link waits for the next pass.
- The pass keeps a `HomeCache` for the home it is on: its stops, where leisure counts, and the class run of its kids and
  of its students. Only what is the same for every resident goes in it, and `ForgetHome` empties it after each tick's
  slice, since a build between two ticks can change a home's stops.
- `DemandCalculator` sets passenger demand from commutes both ways (`SetPeepDemand`), since supply-based demand never starts when peeps board only where a route is planned. It sets it once, after the component loop, which can visit a component several times.

## Leisure, family, night shifts and tourism (DESIGN.md Leisure trips, Night shifts, Tourism and long trips)

- The pass counts outings, family visits and trips at `CountingStop`, the first stop in `OrderPeepStations` order whose
  reach group reaches what the kind needs. Draws read `DrawingStop`: the counting stop once its table offers a choice,
  else the next that does. Counting and drawing must call the same `CountingStop`, or the plan routes demand nobody
  draws. A guest counts and draws only at its bed's station.
- `BuildGroupTowns` rebuilds `group_towns` and `linked_groups` whenever either changes.
- `SetLeisureDemand` (job thread) fills the choices, and `FinaliseJob` installs `leisure_tables`, `family_tables` and `tour_tables` (saved). Table weights are never 0, and load rejects a table that breaks this.
- `PEEP_OUTING_MAX_RIDE_TICKS` and `PEEP_TOUR_DAY_MAX_RIDE_TICKS` must match the trip windows (static_asserts in peep_trip.cpp).
- `PeepTownTags` is computed at every job spawn, uncached, since a cache would differ on a client that joined after the land changed.
- The peep record has no home town (`PeepHomeTown` reads the home tile), and a static_assert keeps it at 48 bytes.
- `CoveredByEmployer` turns a night worker's failed commute into `EmployerDrive` instead of a skip or stranding.
- While a guest holds a bed, `PeepBase` is the bed, so trip code treats it as home. `HeadHome`, `ArriveHome` and `FreePeep` give it back. `guests` and `sights` are rebuilt on load and recounted by `peeps_check`.
- Whether a peep works or goes to school on a peep day comes only from `PeepBusyOn` over `IsPeepWorkday` and
  `IsPeepSchoolDay` (DESIGN.md Weekends and summer holidays). A peep off plans the day in `PlanDayOff`, as one without a
  job, and `CountOutings` averages the same rates over the week, so a rate change goes in both. `StaysInTown` keeps a
  kid's outings on foot near home in both. `KeepsOfficeWeek` closes a workplace at weekends by what it is
  (`IsPeepOfficeHouse`), never by who works there.
  `WorksAtSchool` rests a school's staff on a day with no school. A kid's clinic visit alone leaves town, with
  the adult `FindClinicEscort` picks.
- Kids and students share the class day through `AttendsClass`: the School purpose, `StartSchool`, `MissClass` and
  `skipped_days`. `GoSchool` picks a school by town, `GoStudy` the nearest university within `STUDY_REACH_TILES`
  (`PeepUniversityFor`, also read by the plan pass and the peep window), so a new class-day rule goes in both.
- `peep_school.cpp` answers class lookups from a list of the schools and universities with a crew, built on first use
  and never saved. Code that adds, moves or drops a crew, or rebuilds the store roles, calls `MarkPeepClassPlacesDirty`.
- A stay's `nights` is set at check-in, or at booking for a summer holiday, so a stay with a bed has nights but not the
  reverse (load and `peeps_check` test that).
- Hotel staff are a third of its people and the rest beds, neither residents nor jobs. Hotels of one tile build from `PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS` and bigger ones from
  `PEEP_HOTEL_MIN_TOWN_RESIDENTS`, at the share `PeepHotelShare` gives, whatever the house set's probability.
- Code reads a building's people through `HousePeople`, never `HouseSpec::population`, since a set's `peeps_people/<n>`
  badge on the north tile gives a building more than the 255 a tile holds. `StaffShare`, `HouseBeds` and
  `HouseResidents` build on it.
- `peep_promenade.cpp` lays and grows a resort's promenade (DESIGN.md Resort hotel zone). `GivePromenade` reads only
  the map and draws nothing, so every client lays the same one, and `TendPromenade` runs from the monthly town loop.
  `BuildZoneHouse` sends growth on its tiles to `GrowPromenadeHotel`, and `InTownRoadKeepOut` keeps roads off its plots.
- Festivals (`peep_festival.cpp`, DESIGN.md Town festivals) keep no state: `IsPeepFestivalDay` derives each town's
  dates from its index and the calendar date at each peep day's start, so changing the rule moves every save's dates.
  The tour tables see one only through `PEEP_TOWN_FESTIVAL`, set at job spawn for the join day and the day after. The
  `peeps_festival` override in `_festival_test` is never saved, refused in network games and cleared with the world.

## Town mood and ratings (DESIGN.md Town mood, Company ratings)

- Each ridden leg counts once, when it ends, under `FiguresTown`: `NoteRideMet`, or `NoteRideMissed` with a `PeepMiss` reason. `FailTrip` counts only a leg it ends, since a failed ride back continues the leg. A new place where a ridden leg ends must count it.
- The monthly `UpdatePeepTownRating` moves each company with a station in the town toward `PeepRatingAim`, on the rating plus the stranding debt. The Local authority window reads the same aim, less the debt.
- Town character (`Town::character`, `peep_character.cpp`, [town-character.md](design/town-character.md)):
  `AssignTownCharacters` scores every town after generation places industries and when a scenario starts as a game
  (`OnStartScenario`), `OnPeepTownCharacterFounded` runs the same picks for a town founded in play with the others'
  kept, and a hamlet or satellite takes its parent's. `PeepTownPatience` is the character's patience, doubled under
  1,000 residents and halved from 5,000.
- Waits (`PeepWorld::stop_waits`): each peep passenger that starts waiting at a stop (`Board`, a transfer, a returned
  reservation) queues a stamp per stop and trip. A pickup inside a `PeepPickupScope` (`economy.cpp`, both reserves and
  the load) pops the oldest stamps and adds to the company part of the town the ride is credited to: `boarded`,
  `boarded_weight` (256 inside the patience, down in a line to 128 at 4 times it) and `waited`, minutes capped at
  600. A returned reservation queues as measured, so it is not counted again. Losses with a `PeepLossScope` station
  and the stray sweep pop stamps, and stamps older than 2 peep days are trimmed at the daily fade.
- `PeepCompanyShares` for one company scales its rides by its `boarded_weight / boarded`, the town-wide share stays
  unweighted. `PeepTypicalWait` is `waited / boarded` once `boarded` passes `MOOD_FORGOTTEN`, faded with the rest.
- Company parts (`company_moods`, `PeepShelf::company_stock`) are saved and digested. Every take (`TakeFromShelf`) and spoil (`CloseShelfDay`) shrinks the parts alike, so they never sum past the stock. `ForgetPeepCompany` hands a gone company's parts to its successor.
- Only `ChangeStrandingDebt` may change a stranding debt. It keeps only the points the rating moved, so
  `FadeStrandingDebts` never gives back more than was taken. Code that sets a rating outright calls
  `ForgetPeepStrandingDebt`. In a merger `ChangeOwnershipOfCompanyItems` moves the debt (`HandOverPeepStrandingDebt`)
  before `ForgetPeepCompany` runs.
- `FindRide`, `FindPlannedRide` and `LeisureStops` all order stations through `OrderPeepStations`, so the plan routes the stops peeps use. An Outstanding rating gives the statue bonus through `IsPeepRatingOutstanding`, read by `GetStatueRating`.

## People UI and news (REDESIGN.md Town window, News)

- The Needs window rebuilds its Groceries list and job sums every 100 frames, since a repaint calls `OnPaint` once per clipped piece.
- News and an empty home's land info read `TallyMissCauses`, which sums a reason's misses over the towns they name.
  The Problems window reads the store itself through `ListProblems`. So a new miss site names the town the ride runs to or from, never the peep's base. A missing station records through `NoStationMiss`.
- `TakePeopleNewsSlot` allows one item per town and kind every 30 peep days, only about a town that rates the local company, stranding items aside. `ReadTownNews` marks every shortage as told after a load, join or change of local company, so a load announces none.
- `_stranded_news`, `_shops_news`, `_clinic_news`, `_power_news` and the slot map are not saved or digested, so clients' copies differ. No game state may read them.

## Needs loop (DESIGN.md Needs loop)

- `StepTownHomes` runs for each town once a peep day, spread over 160 steps 270 ticks apart, since all towns on one tick cost 38 ms. No town sheds below `Town::peep_founding`.
- Only `EmptyHome` and `RefillHome` change population. Code that counts a house's residents reads `PeepHousePopulation` (0 for an empty home).
- `EmptyHome` sends the residents to a container camp in the town `PickMoveTown` (`peep_moving.cpp`) picks, setting
  family and the moved mark (`MoveResidentsAway`), and with none in reach moves them out ([moving-house.md](design/moving-house.md)).
- Only a town's own growth step (`TownTickHandler`) may build in a sleeper town. `DrawTownGrowthPlace` makes the one
  draw that picks a satellite, a sleeper or home. Founding, `CmdExpandTown` and the planned fill always grow at home.
- A sleeper grows from its centre under `PeepSleeperStep`, so `OnPeepHouseStarted` notes the house in `sent_homes`.
  `SettleHouse` takes the note on completion and swaps working-age newcomers for city workers (`ListSleeperMovers`).
- The town window's cause row and the Needs window's Moves row read only the moved marks (`PeepTownMovesOf`,
  counted once a tick), so they need no saved state of their own.
- Empty homes (`empty_homes`, saved) and groceries with no food draw grey (`IsPeepHouseGrey`, `IsPeepStoreGrey`) from saved state only, so a joining client draws alike.
- Past the founding size, growth waits for food and power (`PeepTownWaitsForFood`, `PeepTownWaitsForPower`), and the growth cause row reads the same tests.

## Groceries, ware shelves and sites (DESIGN.md Needs loop, Demand model, Building materials and power)

- Every grocery has a `PeepStore` in `stores` (saved), keyed by its crew's work tile. Only `RegisterStore` and `UnregisterStore` change `stores`, `store_blocks` and `town_stores`.
- Ware shelves live in `ware_shelves`, apart from `stores`, since the shopping search, growth wait, grey test and Shops news read every `PeepStore` as a grocery. A builders' yard keeps materials as ware shelves (`IsPeepMaterial`) that shoppers never draw on.
- A shelf's intake, room, want and low line count `ShelfKeeps`, its stock less what its next
  `TAKER_LOW_DAYS` spoiling closes throw out, so a shelf that sells far less than a delivery reopens before it spoils
  (DESIGN.md Town needs: building materials).
- A stock change that can move a grocery between food and none calls `RedrawIfGreyMoved`. Opening or closing an intake calls `UpdateStationAcceptance` at once, except in a store's removal, since there it would read the dying store's tiles.
- Every resident buys (DESIGN.md Town needs: everyone buys). Shelf use counts the whole town, a shelf's room is its
  store's size (`PeepShelfWarehouse`), and `PeepWareShoppers` (past the founding size) still drives trips, growth and
  Needs met. `StepTownStores` takes the founding share's day as draws. `SetWareUse` and `SetGroceryUse` list them,
  and `DrawFoundingFood` and `StepTownWares` take them, leaving `FoundingKeep`: freight on call's `ShelfLowLine`, and
  a portion at all but a fuel shelf. A draw right before its shelf's close also takes the oldest age slot, which
  that close throws out: at the stepping town's own groceries, and at a ware shelf on a day its ages move. A grocery
  draw comes off the groceries where `CountGroceryShoppers` says each home buys.
- Only `SetGroceryUse`, `UnregisterStore`, `ForgetPeepGroceryParts` and `FitPeepGroceryUse` change `grocery_parts`, and `peeps_check` checks the sums. `SetEveryPeepShelfUse` sizes every shelf when peeps move in and on a pre-v31 load, since a joining client loads the server's use.
- Food, goods and clinic trips walk `SHOP_WALK_TILES` (20) a leg (`IsShopping`), other trips 10. `WalkTiles` reads the
  purpose, so a new walk check from no stop uses it through `PlaceWalkHalves`, and one from a stop passes the station
  to `WalksTo` ([walk-zones-lights.md](walk-zones-lights.md)). A shop miss counts only on the way there, so a trip counts once.
- Sites (`building_sites`, saved) finish strictly oldest first in `FinishPaidSites`, which guards against re-entry.
  `TryBuildTownHouse` and `OnPeepHouseStarted` skip while `_town_renewing`. A backyard's renewal runs as growth, with no
  `_town_renewing` and checks `PeepTownMayGrow`, so a home there registers a site. `OnPeepSiteCleared` only frees the place, so
  a command clearing several sites never finishes one it clears next. A payment opens a yard's intake
  (`OpenWantedYardIntakes`) with no station update, since it can run inside unloading.

## Goods trips, clinic visits and meals out

- Read [peeps-errands.md](peeps-errands.md) before changing an errand, a goods, medicine or meal shelf, or an eatery.

## Stores (DESIGN.md Stores become industries)

- `BuildPeepStoreRoles` caches each store type's kinds and look from its badges. `PeepStoresDue` counts every store industry in the town, whoever founded it. `due()` in `houseset/test/check.py` repeats the count table and the village rule, so change both together.
- `BuildMonthlyStore` starts at most one store per town a month, through `BuildTownStore` (owner `OWNER_TOWN`, no news,
  `_store_town` and `_store_replaces` set). Civic kinds and offices (`PEEP_CIVIC_KINDS`) take a turn of their own, so a
  town also starts one of them a month. `BuildTownStoresAtStart` founds everything due.
- Civic kinds ([civic-buildings.md](design/civic-buildings.md)): a place under 1,000 gets village looks by
  `VILLAGE_CIVIC_FROM`, a church only while `church_count` (ITL churches) and our churches are 0, keeping any look it
  has. From 1,000 they count in `STORE_COUNTS` as stores do. `STORE_JOBS` gives each kind's jobs by look, and
  `BuildPeepStoreRoles` drops a type badged with a look of 0 jobs, since a crew of none fails the load. `PlaceDowntown`
  puts town halls and offices on the clearable site nearest `t->xy` within 16 tiles, free land before plain houses and
  then the fewest people in the way at one distance, so offices grow as one cluster. It skips a site whose houses hold
  as many jobs as the store (`PullsDownItsJobs`), and so does `FindStoreSite` over houses for these kinds. Ranked spots come only after. A town hall is due only below a city hall's 5,000, and a city hall counts as
  one, so a city has one hall, though a town hall built earlier stays. A village hall does not count, so a town past 1,000
  builds a town hall beside it. Police and fire stations work a quarter of their jobs at night
  (`PeepStoreNightJobs`), and town halls, post offices and offices keep an office week (`KeepsOfficeWeek`).
- Offices fill a gap (`OFFICE_GAPS`): small offices from 1,000 to 5,000 residents up to 0.45 jobs a resident, office
  blocks from 5,000 up to 0.6, to the nearest office. Jobs come from `PeepJobsByTown`, one pass over every town's houses,
  depots and store crews, counted once per monthly step or start pass, then raised by each store founded and cut by the jobs of the houses
  it replaces (`TownJobsInTheWay`). Offices are due only in a game, since on the title screen the count skips houses. `PeepTownJobs` reads
  it, so a new kind of town job is added there once.
- ITL's shopping centre (local ID 40) holds `ITL_SHOPPING_CENTRE_JOBS` through `HouseRole::job_cap`. Its staff past
  the cap live nowhere, so `HouseResidents` uses the uncapped share, and `PeopleInTheWay` counts them, so pulling it down costs what its size does.
- `FindStoreSite` skips a site that takes a back house's last way in (`PlotKeepsNeighbourWaysIn`, [walk-zones-lights.md](walk-zones-lights.md) Back houses), so more stores fall back to building over houses.
- A player's store needs a town road beside it (`PeepStoreTownBeside`) and flat tops. `ClearStore` costs the rating its footprint's vanilla workplace would.
