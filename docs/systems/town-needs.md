# Town needs: current rules

What towns need delivered (food, wares, medicine, meals out, building materials, power), the stores that hold it, and
the trips and news that follow. The decision pages at the end give the reasons and lose to this page where they
disagree.

## Founding size and who buys
- A town remembers its founding size, the residents when peeps first move in or when it is founded. It never sheds
  below it, and it needs nothing delivered to stay at it.
- Every resident buys (user, 2026-11-17). The growth share (residents past the founding size) makes the trips and
  drives every shortage effect. The founding share draws its use from the stores once a peep day at the town's home
  step, with no trips, and goes without when a store runs short, with no effect on growth, mood or Needs met.
- A draw leaves a store 2 peep days of its shelf's whole use, at most half its room, so it never greys a store or
  turns a shopper away. At a power station it leaves 3 days of the growth burn and one unit of coal.
- Use per resident per peep day: bread 250 g, milk 300 mL, protein 200 g, vegetables 400 g, fuel 1 L, clothes 40 g,
  furniture 50 g, household goods 100 g, medicine 5 g, coal 4 kg.
- Code: `docs/peeps-towns.md` Needs loop.

## Stores as industries
- Every store kind is an industry type of the house set, founded finished by the town (no news) or by a player beside a
  town road on flat ground. Removing one costs rating as its footprint's vanilla workplace does, and the town builds it
  again when due.
- Under 1,000 residents a place gets one village shop (grocery, fuel and bar meals in one). From 1,000 it is a town and
  counts each kind, a town look once per N residents (at least one) and a city look from a size:

  | Kind | Town look, one per | City look, from, then one per |
  |---|---|---|
  | grocery | 1,500 | supermarket, 5,000, 10,000 |
  | café | 750 | restaurant, 3,000, 5,000 |
  | petrol station | 3,000 | service station, 5,000, 10,000 |
  | general store | 3,000 | department store, 10,000, 20,000 |
  | clinic | 5,000 | hospital, 5,000, 10,000 |
  | builders' yard | 3,000 | builders' merchant, 5,000, 10,000 |

  School and civic counts are in `docs/peeps-towns.md` Stores.
- A town starts at most one store a month, the one furthest behind. A new game gives each town every store it is due.
  It stands where it brings the most homes within the 32-tile shopping range, on free land, else over the houses
  holding the fewest people, never over a store, hotel, sight or church.
- A town builds an extra grocery once 500 residents live past the shopping walk from every grocery.
- A grocery with no shelf holding a shopper's portion of any food is drawn grey, and so is a clinic with no medicine.
  A delivery restores them.
- Code: `docs/peeps-towns.md` Stores, Groceries, ware shelves and sites.

## Shelves, room and intake
- A grocery keeps four shelves (bread, milk, protein from meat, eggs, bugos or fish, vegetables). A petrol or service
  station and a village shop keep fuel, a general and department store clothes, furniture and household goods, a
  clinic and hospital medicine, a builders' yard wood, steel and glass. Shelf stock counts resident-days.
- A shelf's room is 2 peep days of what the residents its store is built for use (village shop 500, grocery 1,500,
  supermarket 10,000, café and restaurant 750, clinic 5,000, hospital 10,000, petrol station 3,000, service station
  10,000, general store 3,000, department store 20,000), whoever shops there. A goods or medicine shelf holds at least
  two portions. A builders' yard keeps 7 days of its town's building materials instead.
- Perishable food and medicine spoil: food after 7 peep days, medicine after 54 to 63 (about 60). Bread, fuel, goods
  and materials keep.
- An intake closes when stock fills the room and reopens at half. A shelf whose day's use is half its room or more
  never closes. A closed intake drops the cargo from the station's Accepts with the usual news item.
- A delivery takes only up to the room, for every industry alike (user, 2026-10-15). The rest stays aboard for the
  plan to route on, and the company is paid for what was taken.
- A delivery first fills every store to 2 days of its own shoppers' use, then tops bigger stores up to their size room,
  so a busy store is fed before an empty big one nearby. Freight on call sends a lorry under half the room.
- The industry window reads "Bread: 2.3 of 2.3 tonnes in stock", "no sales yet", or "not accepting" when closed.
- Code: `docs/peeps-towns.md` Groceries, ware shelves and sites.

## Shopping and clinic trips
- Residents past the founding size make errands on a fixed rotation by index and day: food one day in 3, goods one in
  7, a clinic visit one in 50, a meal out due one in 8 (about one in 9.6 in practice). A rarer errand's day wins.
- Food: the nearest grocery holding food within 32 tiles, walked up to 20 tiles a leg, else a planned ride there and
  back. The shopper takes home 3 days of each food. A trip counts once, a quarter per food found.
- Goods: a general or department store, nearest with stock first, 4 tried. The shopper takes 7 days of each kind. A
  trip counts a third per kind found and is a wish.
- Clinic: a clinic or hospital, 8 tried, no distance limit (user, 2026-10-23). The shopper takes 50 days of medicine.
  A visit weighs 50/3 food trips in Needs met, so medicine weighs as much as food.
- A ride counts only with a way home from the store reached, inside the outing ride limit (9,240 ticks). A store
  out of stock sends the shopper to the next store in range holding it.
- Needs met is work, food and clinic trips. Wishes met is goods, meals, leisure and family, and a missed wish moves
  only the rating. The Needs window has a share for each kind, and the Problems window
  lists what each misses ([problems-window.md](../ui/problems-window.md)).
- Code: `docs/peeps-errands.md` Goods trips and clinic visits. Mood and the rows: `docs/peeps-towns.md` Town mood.

## Needs met, growth and leaving
- Past its founding size a town grows and refills grey homes only while Needs met and power are 75% or more, its
  groceries hold food and building sites allow.
- Under 50% Needs met, a town empties homes holding up to 5% of its residents past the founding size a day at 0%,
  scaling to none at 50%. The home with the least happy residents goes first and is drawn grey. After 4 peep days the
  house comes down. A home that refills gets its colours back.
- The growth cause row names one cause, in order Needs met, food, power, building ("Waits for food in its shops").
- Code: `docs/peeps-towns.md` Needs loop.

## Shortage news
- A shortage item goes out when a town's Shops share falls under 75%, decided a peep day after the share first crosses,
  so food misses have built up. It names each food a grocery of the town ran out of, biggest first, or "food" alone.
  A ride part follows ("some" or "even more of its shoppers can't reach its shops").
- All food misses weigh as one cause against each ride reason. A grey clinic gets the same items for medicine.
- A back item goes out once every grocery that ran out of the food holds a portion at two home steps in a row.
- Shortage items and back items each keep one 30 peep day gap per town, so they alternate. A town whose groceries never
  held food sends none.
- Only a company with a rating in the town hears its news. A load or a join counts every shortage under way as told.
- Code: `docs/peeps-towns.md` People UI and news.

## Meals out and restaurants
- A café takes bread, milk and one protein, a restaurant a protein and two other foods as its menu, and four more foods
  as a kitchen. Menus are rolled when the eatery is built, and foods made within 48 tiles of the town centre weigh 4
  times a farther one. The village shop serves meals off its grocery shelves.
- An evening meal is an errand, a third of a peep day's food over the menu's three foods, counted a third per food
  served. A day worker eats lunch one shift in three at the shift's middle, at the nearest eatery within a 10-tile walk
  of the job. A meal with no eatery in walk brings lunch from home and counts nothing. Meals are wishes.
- Eatery shelf room is the town's meals split evenly over its eateries, at least two portions. A kitchen shelf holds a
  week of tasting meals and serves no errand.
- A restaurant draws visitors while its bread, milk and vegetable kitchen shelves and 3 of its protein shelves each hold
  a tasting portion, checked once a peep day. Its terrace parasols open while it draws and fold shut otherwise.
- A drawing restaurant pulls 1,000 as a tourist sight, twice a park, reach 1,320 ticks. A tourist visiting a town with
  one eats a tasting meal once. The Needs window lists restaurants with "draws visitors" or what the kitchen lacks.
- Code: `docs/peeps-errands.md` Meals out, Restaurants as attractions.

## Hotels
- Three hotel tiles in the house set: guesthouse 1x1 (12 beds), town hotel 1x2 (93 beds), resort
  hotel 2x2 (250 beds). A town that turns trips away for full beds builds guesthouses from 300 residents
  and town hotels from 2,000, in every zone but the town edge. Resort hotels stand only in a resort's promenade zone.
- A resort from 300 residents gets a promenade zone, 3 tiles deep and 12 long (20 from 2,000 residents), along the
  shore, up a slope street, or beside a main road. Growth there builds hotels only, and a shore road keeps a seafront
  free of houses. A resort also builds the small hotels elsewhere (user, 2026-11-17). Other characters keep hotels in
  the centre.
- Code: `docs/peeps-towns.md` Houses.

## Power
- A town burns 4 kg of coal per resident each peep day. Every power station within 128 tiles
  (Manhattan, from its middle tile) serves a town, else the nearest at any distance. Map generation places a station
  for every town with none in reach, where it covers the most of them.
- A town's need splits over its stations by the coal their mines can send them, so every coal line to a town is used.
  A mine serving two stations counts once, and towns with fewer stations take first. What the coal lines cannot cover
  goes to the nearest station, so it asks for a new line (user, 2026-12-10, [where-a-need-goes-blueprint.md](../design/where-a-need-goes-blueprint.md)).
- At each peep midnight each station hands out coal, nearest town first, the growth share then the founding share
  from what is left past its keep. Every station serves the towns that wanted it before a town short elsewhere takes
  the rest. A station gives a town at most its crew's output share of what it asked there.
- A station's room is 8 days of what its towns wanted of it at the last pass, at least 52 t (two tipper loads). A
  station whose towns want nothing has no room. A station out of coal or closed leaves its towns the coal they got
  until the next pass.
- Past its founding size a town grows and refills only while 75% or more powered. Under 50% it empties one home every 4
  peep days, and its grey homes come down 4 days later. Power does not affect company ratings.
- News: "X is losing homes, ..." with one of three reasons when it starts losing homes, and "X has power again" back
  over 50%, under the shortage items' limits.
- The town window's Power row reads "Power: 33% from Lowmoor Power Station, 41 tiles NE", naming the station that gave
  the most coal at the last pass (the nearer on a tie, the nearest while none gave any). Click scrolls to it, Ctrl+click
  opens a viewport. A line under it gives coal got of coal needed, in kilograms under a tonne.
- Power crews: `industries.md`. Code: `docs/peeps-industry.md` Power.

## Builders' yards and the growth row
- Past its founding size a town keeps at most 1 building site plus 1 per 100 houses, and starts no home while it has
  that many. Renewal, regrowth up to the founding size, parks and player houses take no site.
- A site finishes at once when its town's yards together hold 4 t of wood, 1 t of steel and 100 kg of glass for each
  person it will hold (residents, jobs and beds alike), oldest site first. Otherwise it builds at the old pace.
- Growth row reads "Building 3 homes slowly, short of wood, no steel or glass" ("no" for a material with under 1 t
  held, "short of" for some but too little), or "no builders' yard". Materials never stop a town and send no news.
- Code: `docs/peeps-towns.md` Groceries, ware shelves and sites.

## Money scale and freight pay
- Freight pays per unit over 30 tiles, fastest delivery: 100 kg or 100 L unit of food, farm produce, raw milk and
  fuel 2, bulk and industrial cargo per tonne or 1,000 L 10, goods crate 4, medicine crate 6, mail bag 3, passenger
4.17,
  cotton and wool 20 per tonne. Each cargo keeps its time curve. Currency is euros at 1 per internal pound.
- A start company has 250,000 as loan, a 550,000 ceiling at 2%.
- A vehicle costs about a year of its own full-load income, so prices follow class and size. The fare is kept as it is
  (user, 2026-11-19).
- Vehicle prices and running: `vehicles.md`.

## Open
- Stock lengths change (agreed 2026-12-10, fresh 3 days, made goods 7, bulk 14, the same at every building). See
  [linked-production.md](../design/linked-production.md) Opening need and `industries.md`. This page describes
  today's 2 day shelves.
- (default) Fuel is a flat 1 L a head, seasons open. See
  [other stores](../design/town-needs-stores-other-and-daily-figures.md).
- (default) The evening meal's food share is to be measured. See [meals out](../design/town-needs-meals-out.md).
- (default) A clinic visit has no time limit ([clinic trips](../design/needs-loop-goods-and-clinic-trips.md)).
- The town window's Power row is to be judged again in play ([power coverage](../design/town-power-coverage.md)).

## Decisions
- [Stores and house set](../design/town-needs-stores-and-house-set.md): store kinds, counts, placement.
- [Stores demand model](../design/town-needs-stores-demand-model.md): per-head use, units.
- [Other stores and daily figures](../design/town-needs-stores-other-and-daily-figures.md): ware shelves.
- [Power pass](../design/town-needs-power-and-reach.md): the coal pass, thresholds, news.
- [Power coverage](../design/town-power-coverage.md): reach, the Power row. Read before changing which power station a
  town draws from, the reach, or the Power row.
- [Delivery room and stocks](../design/town-needs-delivery-room-and-stocks.md): rooms, deliveries up to the room.
- [Builders' yard](../design/town-needs-builders-yard.md): building sites, materials.
- [Money](../design/town-needs-money.md): prices, freight pay, the fare.
- [Everyone buys](../design/town-needs-everyone-buys.md): the founding share's draw.
- [Meals out](../design/town-needs-meals-out.md): menus, evening meals, lunch.
- [Leaving homes and shortage news](../design/needs-loop-leaving-homes-and-shortage-news.md): founding size, grey homes.
- [Groceries and shopping](../design/needs-loop-groceries-and-shopping.md): grocery stock, trips.
- [News audience and ride cause](../design/needs-loop-news-audience-and-ride-cause.md): who hears town news.
- [Shortage wording and back items](../design/needs-loop-shortage-item-wording-and-back.md): wording, food-back test.
- [Goods and clinic trips](../design/needs-loop-goods-and-clinic-trips.md): errand days, portions.
- [Restaurants as attractions](../design/restaurant-attractions.md): kitchens, menus, the sight, the terrace.
- [Hotels](../design/hotels.md): the hotel tiles, the resort zone.
