# Restaurants as attractions

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

Raised (user, 2026-11-19): "do the restaurants as attractions and their menus".

## Decided

- Concept (2026-10-05, [decided.md](decided.md) Tourism): a restaurant's everyday menu leans toward foods made near its
  town, so a fishing village serves fish, and one stocked with every food category, three choices in each or every
  choice the industry set has, becomes an attraction. This wins over the features row's shorthand, "whole menu in
  stock".
- Map (user, 2026-11-19): the second tile already holds a decked terrace with three parasol tables, where walkers seat
  lunch guests. A restaurant that draws no visitors shows its parasols folded shut. One that draws opens them in mixed
  bright colours, with flower planters on the railing and string lights. Tables and chairs stay in place on both, so
  the seats hold. The building pixels stay, only the terrace dressing is generated, Seedream first.
- Windows (user, 2026-11-19): the Needs window lists the town's restaurants under Groceries, in the same rows: place,
  menu, then "draws visitors" or what its kitchen lacks. The restaurant's own window marks its menu foods.

Needs window preview:

```
Groceries
  near Plaza Mayor          all four foods
  12 tiles north of centre  no dairy
Restaurants
  near Plaza Mayor          fish, eggs, bread         draws visitors
  at the centre             meat, dairy, vegetables   no fish, one protein short
```

## Defaults, unless the user objects

- Kitchen: a restaurant takes all seven foods. Its menu is three of them, a protein and two others as now, and only
  the menu feeds evening meals and lunch. The other four only feed visitors' tasting meals. A kitchen shelf holds a week
  of tasting meals (2026-11-19, jgrpp 5b3f9c8915, [town-needs-delivery-room-and-stocks.md](town-needs-delivery-room-and-stocks.md)).
- Full kitchen: bread, dairy and vegetables, plus three of the four proteins, each shelf holding a tasting portion
  (a meal's portion of one food). Our set has one choice of bread, dairy and vegetables and four proteins.
- Local menus: the engine picks each eatery's menu as it is built, from the game's random, so every client gets the
  same. A food made by an industry within 48 tiles of the town centre weighs 4 times one made further. A café's
  protein leans local the same way. The house set's NML menu rolls go, since the engine picks.
- Draws visitors: checked once a peep day, so the terrace never flickers. A restaurant draws while its kitchen is full
  at that check.
- Sight: `Sight::Restaurant` pulls 1,000 per drawing restaurant of the town, twice a park, with a reach of 2 hours of
  ride (1,320 ticks) that grows with the square root of their count, as parks do. Peeps whose own town has one pull a
  quarter as hard, as with every other sight.
- Tasting meal: a tourist visiting a town with a drawing restaurant eats there once in the visit, with odds of the
  restaurants' share of the town's pull that month, at the nearest drawing restaurant. The meal takes a portion of each
  of the six kitchen foods, the three proteins it holds most of. A kitchen that ran short since the check serves what it
  holds and counts no miss, since an empty kitchen already costs the town its pull at the next check.
- Industry window: a restaurant lists its menu foods first, each stock line ending "on the menu".
- Needs window: one row per restaurant, as the grocery rows. The state reads "draws visitors", "no food yet" before
  any delivery, or what the kitchen lacks: missing staple foods by name, then the proteins short, as in "no bread or
  dairy" or "no vegetables, two proteins short". Cafés and village shops are not listed.

## Steps

1. Kitchen and local menus: the house set's restaurant takes all seven foods, the engine picks menus, meals draw only
   the menu, and the industry window marks it.
2. Attraction: the daily check, the restaurant sight, tasting meals, the Needs window list and the console. The job's
   town copy gains the drawing restaurants, which needs `XSLFI_PEEPS` v98.
3. Terrace: the folded and open terrace art, their house set tiles, and the engine swapping the restaurant's second
   tile as it starts and stops drawing.

## Built step 1

- `PickPeepEateryMenu` picks each café's and restaurant's foods as it is built, start-of-game stores included. It draws
  from the industry's own 16 random bits, so no shared random stream moves and every client picks the same.
- A restaurant's menu is a protein, then two foods from the rest, each local food weighing 4. A café keeps bread, dairy
  and one protein, which leans local the same way. With no protein loaded, a restaurant's first pick takes any food.
- The menu is the first three cargos of the industry's accepted list and the kitchen is the rest. The industry saves
  that order, so no save chunk changed.
- Kitchen shelves stock and spoil as menu shelves do, but no meal, lunch or errand search sees them until step 2.
- The restaurant's industry window ends each menu stock line with ", on the menu". `peeps_stores` prints an `eatery`
  line under each café and restaurant with its menu, kitchen and the foods made near its town, and `peeps_wares` marks
  kitchen shelves.
- The houseset's NML menu rolls are gone, and its test takes a café's three foods and a restaurant's seven.

## Built step 2

- The daily check, the sight, the tasting meal and the Needs window list follow the defaults above. Engine notes are
  in [peeps-errands.md](../peeps-errands.md) Restaurants as attractions.
- A restaurant only counts toward the draws once some meal shelf exists, so one built while its set loads no meal
  cargo never draws on an empty kitchen.
- A tourist eats the tasting meal on arrival, away from home only, and a crowd walk to a stadium or festival eats none.
  The peep does not walk to the restaurant, so the meal shows on the shelves and counters, not on the map.
- A kitchen filled since the last check reads "draws visitors from tomorrow" until the next check sets the flag.
- `peeps_restaurants <town | all>` prints the rows with the town's pull share, tour demand and tastings, and
  `peeps_info` counts drawing restaurants and tasting meals.

## Built step 3

- The terrace art is `art/store_restaurant_village/store_restaurant_terrace_sprites.png`, cut by
  `tools/industrysets/terrace_sprites.py` in sprite 1's box: cell 0 folded, cell 1 open with planters and lights.
- The daily check sets the animation frame of each restaurant tile to 1 while it draws and 0 otherwise, and the house
  set's terrace tile (ID 10) draws the cell its frame names. Engine notes are in
  [peeps-errands.md](../peeps-errands.md) Restaurants as attractions.
- The tile keeps its ID, so the lunch seats keyed by it hold, and no save version changed.
- `peeps_restaurants` ends each row with its tiles' frames.
