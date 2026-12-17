# Goods trips, clinic visits and meals out

The rules a new errand code path must keep, beside docs/peeps-code.md.

## Goods trips and clinic visits (DESIGN.md Goods and clinic trips)

- `ErrandToday` picks a resident's errand by index and day (`ErrandOnDay`): a clinic visit 1 day in 50, goods 1 in 7,
  food 1 in 3. An errand falling on a rarer one's day moves to the next day, and one that would move twice is dropped. A
  meal is due 1 day in 8 but takes only a day the others leave free, so it comes up about 1 in 9.6 and never thins
  shopping.
- `PeepWorld::errands` (saved) holds the wares an errand still looks for, from `GoErrand` until `NoteErrandEnd`
  counts the trip once and erases it. `RunErrand` sends the peep on to the next store holding the rest
  (`FindWareStores`, `HeadForStore`). A ride miss while it is open ends it through `NoteRideMissed`, one heading home
  only counts its legs. `ArriveHome` and `FreePeep` erase it too, and `peeps_check` checks every entry is a peep out on
  an errand.
- Town `wanted`/`met` count each errand once, a clinic visit as `PEEP_CLINIC_WEIGHT`. Its legs count only in
  `goods_meal_rides`/`clinic_rides` and the companies' rides, as shopping legs count in `shop_rides`. Misses keep plain
  counts, a visit as one ride, and so does the Problems window. `TallyMissCauses` weighs Clinic misses for ranking, and
  an empty home's land info prints `PeepMissTotal::count`, never `amount`.
- `HeadForStore` takes a store, walked to or ridden, only with a walk or planned ride home from it, since a store
  reached from another may lie past the walk home. A goods ride counts only when its route there and the one home take
  at most `PEEP_OUTING_MAX_RIDE_TICKS` and the time left before home time (`RideTicks`, by the links' timed travel as
  the planner reads it). Clinic visits try 8 clinics, goods trips 4 stores. A leg on that finds no way counts the rest
  as that ride miss, else as out of stock.
- The founding share draws every ware shelf each day, the growth share only fuel, since shoppers above the founding
  size take goods and medicine on their trips (`StepTownWares`). A goods or medicine shelf's room holds at least two
  portions, since one shopper takes a whole portion. Only medicine shelves set `held` and company parts, which the
  Clinic news, the grey clinic (`IsPeepStoreGrey`) and the companies' food halves read.
- `stocked_shelves` (goods, medicine and menu shelves holding a portion) and `errand_shelves` (all of them but kitchen
  shelves, see Meals out), by ware and tile, are rebuilt on load and checked by `peeps_check`. Code that changes a ware
  shelf's stock calls `SyncStockedShelf` after it, and only `RegisterStore` and `UnregisterStore` add or drop ware
  shelves.

## Meals out (DESIGN.md Town needs: meals out)

- `PickPeepEateryMenu` sets a café's or restaurant's foods in `OnPeepIndustryBuilt`, before its `populated` check, so
  stores built at the game start get one. It sets `Industry::accepted`, menu first, and draws from `Industry::random`
  alone, so no shared random stream moves. The industry saves the order, so the menu needs no save field. Foods made
  within 48 tiles of the town centre (`PeepLocalMealFoods`) weigh 4.
- The menu is the first `PEEP_MEAL_FOODS` accepted cargos. A restaurant's other 4 foods are its kitchen
  (`IsPeepKitchenWare`). A kitchen shelf's use is its sales, at least 2 portions over `STORE_WAREHOUSE_DAYS`, and its
  room `PEEP_SHELF_DAYS` of that (`PeepShelfGoods::Kitchen`), so its intake closes once a delivery fills it and
  reopens 2 peep days before it spoils. It takes deliveries and spoils. It stays out of
  `errand_shelves` and `stocked_shelves` and gets no founding draw. `ServeMeal` skips it, so only tasting meals eat
  from it (Restaurants as attractions).
- An eatery's foods sit on meal ware shelves (`IsPeepMealWare`), never in `stores`, so no grocery check sees them.
  `ShelfWare` maps a food to its meal ware only at an eatery (`IsEatery`).
- A village shop is a grocery with the Restaurant role, listed in `meal_groceries` (rebuilt on load). `ServeMeal` takes
  its meals off the bread, milk and protein grocery shelves, with no company food credit.
- A meal errand (`EatMeal`) eats at one place and goes on to none. `errands` holds the menu foods it missed, and
  `NoteErrandEnd` counts a third of a meal per missed food, at most 3. Its legs count in `goods_meal_rides`.
- Lunch (`EatLunch`): `StartShift` marks a day worker's lunch by setting `target` to its work tile and waking at
  half a shift. The mark needs no save change and moves with a crew (`FollowMovedCrews`), and `peeps_check` counts a
  mark off the job or on a night shift as a bad entry. A shift whose job ended under the mark ends at its next wake.
- `FindWalkEateries` finds the nearest eatery in walk of the job and the nearest with stock, café, restaurant or village
  shop, the job's own place included. `NoteLunch` counts it as a meal (`CountMeal`), with no ride and no company share.
- Each meal shelf's use is the town's meal use (`PeepMealUse` of its shoppers) split evenly over its eateries,
  whatever the others serve, with room for two portions at least. The store size floor in `PeepShelfWarehouse`
  calls the same helper, so the two rates can't drift.

## Restaurants as attractions (DESIGN.md Restaurants as attractions)

- `CheckPeepRestaurantDraws` runs at peep midnight, restaurants by industry index. One draws while every bread, dairy
  and vegetable shelf it has, and 3 of its protein shelves (each one it takes when it takes fewer), holds
  `PEEP_MEAL_PORTION`. Cafés and village shops never draw. Its digest feeds the tick checksum.
- `PeepWorld::restaurants` keeps, by industry, the `draws` flag and `stocked`, set by `StockStoreShelf` on a meal
  delivery so the Needs window can say "no food yet". The check rebuilds it, keeping only entries with a flag set,
  and `OnPeepIndustryRemoved` drops one. Saved ([peeps-save.md](peeps-save.md)).
- A link graph job copies each town's drawing count into `TourTown::restaurants` at spawn, so `Sight::Restaurant` in
  `linkgraph/peep_demand.cpp` reads no live state on the job thread.
- Tasting meal: `Arrive` of a tour away from home, not in a crowd walk, draws against `PeepRestaurantPullShare` (the
  restaurants' share of the town's pull this month, 65536ths, with a festival today or tomorrow as the job tags it)
  from `PeepWorld::random`. `ServePeepTastingMeal` then takes up to a portion of each staple and of the 3 proteins held
  most at the drawing restaurant nearest the stop, with no company food credit and no miss. A kitchen emptied since
  the check serves nothing and counts no meal. The peep does not walk there.
- `PeepTownRestaurants` builds the Needs window's Restaurants rows, `peeps_restaurants` prints them with the town's
  pull share, tour demand and tastings, the `peeps_stores` eatery line ends with the flag and what the kitchen lacks,
  and `peeps_spoil eatery` empties one meal shelf.
- Terrace: `CheckPeepRestaurantDraws` sets each unanimated restaurant tile's animation frame to its `draws` flag,
  every check, and marks a changed tile dirty. It skips a tile with an animation or triggers, so it never fights
  another writer, and the map carries the frame to a joining client. A restaurant with no crew yet gets frame 0.
