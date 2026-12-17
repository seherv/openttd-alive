# Town needs: store kinds, counts and the house set

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

User proposal (2026-10-02):
- Every settlement has a grocery store (bread, milk or soy milk, one protein, one vegetable), a restaurant (two random foods), a gas station (fuel), a school and a hospital (medical supplies).
- Farms are permanent homes for some peeps, who still travel. Schools, parks and offices appear in some villages and
  nearly all towns. Industries sit anywhere and hire nearby, with some very long commutes. Offices sit in towns and
  cities, many tied to industries (managing them, consuming their products).
- Summer and winter: many peeps stop working, a few (mostly students) work more for tourists. Weekends and holidays send peeps to random places near and far. Many cities and some towns have tourist attractions with a relevance level that sets how far they pull visitors.

Decided: every settlement has a grocery store, a restaurant and a gas station. Schools and hospitals start at town size, so hamlet and village peeps travel to a town for them.
Decided: needs are categories. Every grocery needs bread, one milk (dairy or soy), one protein, one vegetable, any type
within each. Decided (2026-10-05): the food needs are first-class and come from our own industry set. Only our set has
to work, so no generic FOOD cargo stands in for FIRS, arctic or tropic games. How the set marks which need a cargo fills
is the industry set session's call.
Decided: food has a maximum shopping range, so unfed regions cannot be fed by flying to shop. Decided: founding-size
population is self-sufficient (implied local gardens and farms), only growth above it needs delivered food. Without food
the extra population leaves over a few weeks, down to the founding size. This keeps the map alive at game start.
Decided (2026-10-05): cargo goes to buildings, never to a town. A grocery, restaurant or gas station accepts its own
cargo and keeps the stock, and homes within shopping range shop there. No delivery is credited to a town, so a station
never belongs to one. The RVG Game Script credits the town a station is named after, and its players lost deliveries to
neighbours and had to fund industries just to have a drop point.
Decided (2026-10-05): every change in the game is gradual, on the way down and on the way back up. Peeps notice a shortage slowly and forget it slowly, as people do, so the player has time to react, and a news item can warn. A store short on one food lowers happiness a little at a time.
Decided (2026-10-05): when a store runs out, its shoppers go to another store of that kind within shopping range, in their own town or a neighbouring one. Default unless the user objects: the shopping range is 32 tiles, walked or ridden like any trip.
Decided (2026-10-05): a town has one store of each kind per a set number of residents, at least one. A big city has several. Each new store goes where the most homes are far from a store of its kind. The counts are in the own house set entry below.
Decided (2026-10-05): no store work starts before the industry set exists, and no stand-in buildings fill in for stores. The industry set session draws the store art once the industry set is done.
Decided (2026-10-05): every low share or unmet need in the town window comes with one short line naming its biggest
cause, like "142 skipped, no route to Ashby" or "Store out of milk". Sized for the small window, a sentence at most.
RVG's players could not tell why growth stopped from a bare "382 / 114".
Decided (2026-10-05): the industry set is our own, built from art found online. Picks per need are in Industry set scouting.
Decided (2026-10-06): a general store sells goods by kind (clothes, furniture, household goods), as the grocery sells
food by kind. A store short of a kind sends its shoppers to a store in another town or city for it, so a town that only
gets furniture pushes people elsewhere for the rest. The user agreed (2026-10-06) that general stores start at town
size, like schools and hospitals, and that goods shopping has no 32 tile cap, it reaches as far as leisure outings.
Labels and the factories are in Industry set scouting, Economy.
Decided (2026-10-06), own house set:
- It starts with the stores only, loaded beside ITL Houses. ITL keeps homes, workplaces, hotels and sights through the engine's tables.
- Each kind gets a town look and a bigger city look:
  - grocery: 1x1 shop, 2x2 supermarket
  - restaurant: 1x1 diner, 1x2 restaurant
  - gas station: 1x1 pumps, 2x1 forecourt
  - general store: 1x1 shop, 2x2 department store
  - school: 2x1, 2x2
  - hospital: 2x2 clinic, 2x2 block
- Hamlets and villages get one 1x1 village shop with a cafe and a fuel pump. It counts as their grocery, restaurant and gas station.
- Roles are badges in their own class, peeps_role, which the house picker offers as an "Any Role" filter. The industry
  class peeps reads "Production", so houses need their own. The labels are home, workplace, home_above_shop, hotel,
  sight, grocery, restaurant, gas_station, general_store, school and hospital. A building can carry several, as the
  village shop does.
- Looks are badges in a second class, peeps_look, which the house picker offers as an "Any Look" filter (2026-10-06).
  The village shop carries peeps_look/village, the six town looks peeps_look/town and the six city looks
  peeps_look/city. The engine counts a kind's town and city looks apart by this badge, since a clinic and a hospital are
  both 2x2 hospitals. It finds the village shop by its look, not by its three store roles, which another set's home
  above a shop could come close to. A store without a look badge counts as a town look, so a set that carries only roles
  still works.
- Stores have house probability 0, so random growth never builds one, and the engine builds the kind that is due.
- A store accepts its cargos at 8/8, since houses take up to 16 cargo types, so a station near one takes them.
- Cafés and restaurants take no food until they have a use for it (user, 2026-10-09, first play test, built 2026-10-09,
  commit 7375ccb). They accepted the same food cargos as groceries with no shelves, so a station whose catchment held a
  café but no grocery read "Accepts: Dairy" and swallowed every load: about 5,000 t of dairy in the user's game, while
  no grocery on the map had ever been fed. With food only on groceries, a station that accepts a food always feeds a
  grocery, except while a new grocery is being built: it takes food from the start, but its shelves come when it is
  finished, so food delivered before then vanished, until stores became industries, which keep food from the day they
  are founded. The set keeps its grfid and version, so a save from before loads it as a compatible NewGRF in single
  player, and each station drops the food at its next acceptance update, within 250 ticks: on the user's play save, 8 of
  the 30 stations taking food stopped and the other 22 kept it. A network game refuses a compatible NewGRF, so a save
  for one is loaded and saved again in single player first.

- Stores become industries (user, 2026-10-09, first play test). Every store kind that takes cargo becomes an industry at
  once, even inside a town, so its window shows what it holds and needs, and the land info tool has nothing to add on a
  store. Industries exist for people, so stores are where every chain ends, and each kind consumes what it takes.
  Players found and remove store industries freely. Every store industry in a town counts toward the stores the town is
  due, whoever founded it. Thousands of industries are fine, and today's industry filters are enough (user). Saves from
  before need a new game.
  - First slice (user, 2026-10-09, built 2026-10-09, jgrpp 070740b): one industry type per store look, with today's
    names, art, sizes and jobs. Map generation and random founding never place one, only towns and players. A player
    founds one inside a town by a town road. Removing one costs the rating that demolishing houses of its size costs,
    and the town builds it again when due. Houses take only passengers and mail. Groceries keep their four shelves and
    today's food scale until the demand model is merged, and the other kinds take their cargo as today. No news when a town
    builds a store.
    - Built: all 13 looks are industry types in the store set, with no map generation or random founding chance, and the
      house versions are gone. A town founds its stores finished, owned by the town, with no news, though AIs and game
      scripts get the opening event. A player founds one beside a road the town built, which names the store's town, on
      tiles that top out at one height, as a house's must, and the player demolishes any house in the way first.
      Elsewhere the error reads "can only be built in a town, beside a road the town built". Removal costs the rating
      the vanilla workplace of the same size takes: 130 for 1x1 as an office block, 200 for 2x1 as a tall office block,
      150 for 1x2 as a hotel, 300 for 2x2 as a shopping mall, and the town council refuses as for houses. Fund costs are
      placeholders until the money step: 4, 8 and 16 times the base by size. The grocery window shows its shelves as
      stock lines in resident-days (REDESIGN.md Industry window), and an empty grocery is still drawn grey. Save version
      24 keys shelves by the grocery's work tile, so an older save's shelves drop. Store jobs keep the houses' place:
      job seekers fill industry jobs first and a store's staff after them, store workers still move to industries, and
      store jobs pull outings as before. The vanilla economy leaves stores out of its random production changes, its
      subsidies and the industry count random founding keeps up, so their numbers change none of those rates. Seen on
      the new standard save: AIs see groceries as industries, and 6 of 370 got food from them.

- A store's people are all jobs.
- Store counts (user, 2026-10-06). A place under 1,000 residents is a village with one village shop. From 1,000 it is a
  town with its own grocery, café, petrol station, general store, school and clinic, so village peeps ride to a town for
  the last three. Town looks and city looks keep separate counts, so a city keeps its small stores and adds big ones. A
  town look comes once per the number of residents in the One per column, at least one. A city look comes first at the
  From size, then once more per the number in the Then one per column.

  | Kind | Town look | One per | City look | From | Then one per |
  |---|---|---|---|---|---|
  | grocery | grocery | 1,500 | supermarket | 5,000 | 10,000 |
  | restaurant | café | 750 | restaurant | 3,000 | 5,000 |
  | gas station | petrol station | 3,000 | service station | 5,000 | 10,000 |
  | general store | general store | 3,000 | department store | 10,000 | 20,000 |
  | school | school | 2,500 | secondary school | 5,000 | 10,000 |
  | hospital | clinic | 5,000 | hospital | 5,000 | 10,000 |

  A town of 1,000 gets 6 stores, one of 10,000 gets 38 and one of 20,000 gets 76. Their jobs add 0.05 to 0.09 per resident to ITL's 0.58.
- Measured (2026-10-06), towns at game start with ITL, counting residents. With the user's town settings (normal count,
  1 city in 3, initial city size 10) on new 1024 and 2048 maps and in the user's own 2048 game, cities have a median of
  2,500 residents and other towns at most about 500. The 1,000 step falls in that gap, so the cities are the towns. They
  are a third of all places and 86% of people. Village peeps ride a median 60 tiles to the nearest town, and 43% of them
  live over 64 tiles away. 2 to 5 cities per map start past 5,000, so a map starts with a few hospitals. With default
  town settings (initial city size 2) no town reaches 1,000 at start. Such a map starts with village shops only.
- Built (2026-10-06) as houseset/:
  - Gemini drew every look, the petrol stations too, in eight 2x2 scenes for 82 cents with retries.
  - Names: Village Shop, Grocery and Supermarket, Café and Restaurant, Petrol Station and Service Station, General Store and Department Store, School and Secondary School, Clinic and Hospital.
  - People, all jobs: village shop 4, grocery 8, supermarket 40, café 6, restaurant 20, petrol station 3, service station 8, general store 6, department store 60, school 30, secondary school 80, clinic 40, hospital 150.
  - Each store takes its cargos at 8/8, plus passengers and mail. A grocery, supermarket or village shop takes bread, dairy, meat, eggs, bugos, fish and vegetables, and the village shop takes fuel as well. Cafés and restaurants take only passengers and mail (2026-10-09).
  - A game without the set falls back to a vanilla workplace of the same size: office block, tall office block, hotel (the only 1x2 workplace) or shopping mall.
  - On a 12 month test map where towns grow stores on their own, all 13 appeared, each taking its cargos. With the real
    build and the engine's stores stage (jgrpp cec5b64), every town of a 128 map with the user's town settings held the
    stores it was due on the first tick, 32 in 9 places. A clinic given the city look by mistake left the three towns of
    about 2,000 with no clinic, which the test reports.
- Stores stage, first slice (2026-10-06, commit cec5b64):
  - The engine reads each house's peeps_role and peeps_look badges. A house with a role badge takes its role from the
    badge, so the restaurant that substitutes a hotel has 20 jobs and no beds. A house without one keeps its
    substitute's role, so ITL's hotels and parks are unchanged. A hospital in its city look works a quarter of its jobs
    at night, like a hotel, and a clinic works days.
  - A town builds at most one store a month, the one furthest behind its count. On the first tick of a new game, a scenario or a save from before peeps, each town gets every store it is due, finished, before peeps move in. A place that shrank below 1,000 keeps its grocery and gets no village shop.
  - Placement ranks the town's homes by how many residents a store there brings closer to one of its kind, counting
    distance only within the 32-tile shopping range. The store goes on free land by one of the town's roads within 4
    tiles of the best spot, else of the next best, else up to 16 tiles from the best spot. The user is fine with stores
    at the edge of town, which is common in real ones (2026-10-06, commit 629a897). Only with no free land in that reach
    does it go over the plain homes and workplaces near a spot that hold the fewest people, never over a store, hotel,
    sight, church, stadium or protected house. Tried spots stay 4 tiles apart, so a full block costs one try.
  - Towns never rebuild a store into another house. A store that goes anyway (a player, a flood, an industry built in town) is due again and comes back the next month.
  - Nothing new is saved. Store counts come from the town's building counts and roles from the loaded NewGRFs.
  - Stores take their cargos and pay like any house, and the cargo is gone. Stock and shopping trips come next.
- Measured (2026-10-06) on a new 1024 map with the user's town settings, ITL, the industry set and the store set, seed 42, then 12 months with every town grown by 5% of its houses a month:
  - At start, 1,051 stores in 339 places, none over houses. Towns hold 287,492 residents after the first month and
    450,498 after 12, against 291,281 and 455,284 without the store set, about 1% fewer. When stores looked for free
    land only within 4 tiles, 326 of 1,028 went over houses and towns stayed about 5% behind.
  - After 12 months, 1,336 stores, 286 of them from the monthly step, none over houses. Every step found a site.
  - In towns past 1,000, residents live a mean 6.5 tiles from the nearest café, 9.8 from a grocery and 13.1 to 15.4 from the other kinds, against 12.0 from the town centre. With the 4-tile search the other kinds stood 1 to 2 tiles closer.
  - The run took 7.2 s against 6.4 s without the set. Peep checks were clean every month. With the 4-tile search (commit cec5b64), a dedicated server and a client that joined from its save matched on every peep and store count after 14 months.

## Checkpoint: town needs

town needs. Session openttd-alive-50 owns the industry set and the store house set, and new items for either go there.
Store decisions, including the counts per kind and the 1,000-resident town step (2026-10-06), are in DESIGN.md Town
needs. Default unless the user objects: a 32-tile shopping range. The engine builds the stores a town is due and takes
every role from the badges (commit cec5b64, DESIGN.md Town needs, Stores stage). The needs loop is agreed (2026-10-07,
DESIGN.md Needs loop) and builds next, slice by slice.

## Checkpoint: own house set

own house set (session openttd-alive-50). Stores built 2026-10-06 (commit 4a74ae0, DESIGN.md Town needs, own house set):
13 stores beside ITL, none built at random. The engine builds the stores each town is due by their peeps_role and
peeps_look badges (jgrpp cec5b64). Since 2026-10-09 they are industry types of the same set (jgrpp 070740b, DESIGN.md
Stores become industries, First slice). Later, only if ITL's numbers get in the way: our own homes, workplaces, hotels
and sights.
Quarter tiles and backyards: [quarter-tiles.md](quarter-tiles.md).
