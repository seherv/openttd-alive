# Industry giants

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

A few huge industries of each type with smaller ones around them, so the big lines and stations grow around the giants.
Agreed and built 2026-12-03. How its parts fit is on [industry-giants-blueprint.md](industry-giants-blueprint.md).
Read before changing how many industries a map gets or how big they are.

## Raised

- 2026-11-16 (user): "what about our earlier idea of big industries tthat supply lots of smaller industries? still
  possible?" It was read as one plant with many small takers and answered by supply links
  ([linked-production.md](linked-production.md)). No page held the earlier idea.
- 2026-12-03 (user): "where are we on the industry size distribution? i believe we said we would have maybe 2
  megaindustries of each, and a few middle/small sized industries to simulate the real world, and to build lots of infra
  and logistics around the megaindustries. is that still on?"

## Today

- A fresh 1024 map at normal density has about 630 industries besides stores and power stations. Seed 1 has 25 coal
  mines, 23 iron ore mines, 10 steel mills, 19 refineries and 66 mixed farms.
- A site starts at half to 1.5 times its type's table rate
  ([industry-size-at-a-glance.md](industry-size-at-a-glance.md)), so the biggest makes 3 times the smallest. Seed 1's two
  biggest coal mines dig 13% of its coal.
- A factory has no size (user, 2026-10-09). It works whatever arrives and keeps its type's fixed crew, so a giant steel
  mill would play like any other.
- A production rate tops out at 255, about 16 times the table rate of 16.

## Directions

- A, giants among mines, oil and factories (pick). Each of those types gets 2 giants, about 3 middle sites and about 7
  small ones, at the same total output as today. Farms, forests, sand, fishing, food works and power stations stay many
  and spread, since towns need them close.
  - Coal on seed 1: 12 mines in place of 25. The giants dig 3,500 t a day each, 60% of the coal, with 840 jobs each.
  - A giant's site is far bigger, arranged from its type's own tiles, so no new art. Freight stops reach 1 tile, so a
    longer edge has room for several stations.
  - Small sites stay as the first customers of a company with one truck.
- B, giants of every type, farms and food included. The closest to the user's words. Towns would get about 12 dairy farms
  in place of 28, and food would come from far away.
- C, giants grow. The map starts as today, and a well served site may grow far past its start. No change to world
  generation, but no giant stands at the start to plan around, and its site keeps its small look.

## Round 2 (user, 2026-12-03)

"a makes a lot of sense but so do b and c partially b reminds me of companies like puleva or asturiana de lacteos, and i
guess they get the milk from a few macrogranjas but also from tiny local farms scattered all around the country. and if
an industry does well it grows so... yeah. i'd like to discuss which industries aside from energy deserve the mega size
with data from the real world (think spain and maybe a few other example countries)"

Real figures (looked up 2026-12-03), each with its source:
- Steel mill: ArcelorMittal makes about 4.5 of Spain's 12 Mt a year, and its Asturias works is the one blast furnace site
  of 22 (press report, spain.arcelormittal.com). Thyssenkrupp makes about 11 of Germany's 35 Mt, and calls its Duisburg
  site Europe's largest (thyssenkrupp-steel.com).
- Iron ore mine: LKAB's mines in northern Sweden dig 86% of the EU's ore (lkab.com, 2025 report).
- Plastics plant: the Tarragona complex makes 25% of Spain's chemicals (mincotur.gob.es).
- Dairy: Puleva's Granada plant may make 400 million litres a year, about 5% of Spain's milk (juntadeandalucia.es, older
  permit). Its owner Lactalis buys from 1,405 farms (elespanol.com). Arla Aylesbury takes 1,000 million litres from
  about 900 farms (farmersjournal.ie).
- Dairy farm: of Spain's 10,862 farms in 2023, the 55 biggest deliver 11% of the milk at about 41,000 L a day each, and
  the 328 biggest 28%. The smallest 4,312 deliver 6% (mapa.gob.es, estructura del sector vacuno lechero 2019-2023).
- Abattoir: Spain slaughters 53.9 million pigs a year (mapa.gob.es). Litera Meat in Binéfar says it takes 6.5 million of
  them, others say 3.5 million. Tönnies in Rheda did 20,000 to 25,000 a day in 2020 (toennies.de).
- Household goods factory: BSH's Łódź dishwasher plant was planned at 3 million a year with 1,500 jobs (property-forum.eu).
- Glass works: 21 factories across Spain (interempresas.net). Pharma lab: 174 plants in Spain, about 200 people each
  (farmaindustria.es).
- Furniture, textile and clothing: thousands of firms in Spain, most under 10 people, 28 fashion firms over 250
  (interempresas.net, modaes.com). Germany has a giant kitchen maker, nobilia, at 3,900 kitchens a day (nobilia.de).
- Bakery: about 10,500 firms in Spain in 2013, 550 of them over 20 people (agronewscastillayleon.com).
- Greenhouse: Almería's farms average 2.5 ha, yet hold half of Spain's greenhouse area (mapa.gob.es, older
  figures).
- Sand pit: about 1,700 quarries and gravel pits in Spain. Past 40 km the truck costs more than the sand
  (interempresas.net, consumer.es).

Proposed from them:
- Giants: steel mill, iron ore mine, plastics plant, dairy, abattoir, household goods factory.
- Energy (the user takes it as giant already): coal mines, oil wells and refineries get giants. Power stations stay
  spread, since each feeds the towns within 128 tiles.
- A few big farms among many small ones: dairy farms (measured). Arable and mixed farms are assumed the same.
- Clusters: greenhouses, many small ones side by side in one region.
- Spread as today: sand pit, glass works, pharma lab, bakery, textile mill, clothing and furniture factories, forests,
  fishing, cotton farms. Forests, fishing and cotton are assumed, not looked up.
- Direction C is mostly in the game already, since an industry that sells all it makes grows each month. A factory has no
  size, so it cannot grow until it gets one.

## Round 3 (user, 2026-12-03)

"let's not entirely forget the tiny town farm either, those have a charm of their own too, and our plan is not to go full
brutal capitalism in the game, but we do acknowledge that things grow. we obviously gotta coordinate with the refactor
session because they were doing a price balancing too"

- Agreed: tiny farms by towns and villages stay, and industries may grow.
- Proposed for a tiny farm: smaller than today's smallest, one van's work, with a few fields at the edge of its town.
  - It never fades or closes for want of a stop, which any other unserved industry does today
    ([linked-production.md](linked-production.md) Growth and closing).
  - Its town builds round it and leaves its fields alone. Today's rule lets a town take the fields of an unserved farm
    ([farm-fields.md](farm-fields.md)), so this is an exception.
  - Served well it grows into a small farm and stops there.
- A giant does not push small farms out. Farms on one network sell the same share of what they make when there is too
  much, whatever their size.
- Prices (refactor session, 2026-12-03): its price work leaves freight pay, vehicle prices and industry output alone, so
  the two do not collide. It changes running costs of road vehicles, trams and ships, and passenger fares by mode.
  - A van that waits days for a full load pays running cost while it waits. So a tiny farm makes about a van's load a day,
    or its line runs on call ([lines-on-call.md](../lines-on-call.md)).

- Distance (user, 2026-12-03: "but we'll have vehicles travel longer distances on average with the megaindustries, no?").
  Yes. Estimated with random sites on a 1024 map: today's nearest steel mill is about 215 tiles away and the nearest dairy
  140, a giant's nearest giant about 490. With 60% of freight going to giants, trips grow 1.7 times for ore and 2.6 for milk.
  - Measured 2026-12-03 with a box truck on a 156-tile trip: its round trip takes 3,190 ticks against 1,866 at 56 tiles.
    So a truck earns about 13% more a year on ore (365 tiles against 215) and 31% more on milk (375 against 140), leaving
    out the pay cut for slow delivery.
  - Each tonne pays by distance, so the same freight pays a company 1.7 times as much for ore and 2.7 for milk, with 1.5
    to 2.1 times the vehicles. Customers, not money, limit a company ([town-needs-money.md](town-needs-money.md)), so no
    price changes now. Measure again with `peeps_money lines` on the standing save once the giants are built.

## Round 4 (user, 2026-12-03)

"i am okkay with protectting tiny farms and letting them grow into small farms at most, and i also don't wanna lose how
even big dairies need to get TONS of tiny suppliers to keep up their ridiculous output. let''s not make mega always depend
on mega. also didn't we saythat household goods had mostly scattered tiny industries too? (not opposed to mega furniture
factories btw) and i am actually okay wth making factories physically bigger now, i am totally okay with you cutting the
relevant part in code and sticking it together like you did with the greenhouse back then. we do need the size to be
visible"

"and yes i am actaully all for the longer distances, that's entirely what this game is about"

- Agreed: the tiny farm rules of Round 3, longer trips, and a factory's site shows its size.
- A giant factory never runs on giant suppliers alone. Proposed: the giants and big farms of a supplier type make about a
  third of its output together, and the giant factories can work 60% of it. So they need many small suppliers.
- Scattered tiny firms were furniture, textile and clothing (Round 2). Household goods was listed as a giant on one plant,
  its weakest case. Proposed: furniture and household goods get 2 giants each and many small sites.
- Proposed for a factory: its size sets the most it can work a day and its crew. This reverses the 2026-10-09 rule that a
  factory has no size, and the user has only agreed to the bigger site.
- The site sizes are drawn from the types' own tiles, in three sheets waiting for the user's sign-off.

| Type | Small | Middle | Giant |
|---|---|---|---|
| Steel mill | 9 | 24 | 72 |
| Iron ore mine | 6 | 16 | 56 |
| Coal mine | 6 | 12 | 42 |
| Oil refinery | 6 | 24 | 56 |
| Plastics plant | 9 | 15 | 60 |
| Dairy | 6 | 14 | 48 |
| Abattoir | 6 | 16 | 60 |
| Household goods factory | 6 | 15 | 42 |
| Furniture factory | 5 | 10 | 49 |
| Oil wells | 9 | 20 | 56 |

- Farms show their size by their fields ([farm-fields.md](farm-fields.md)): about 15 for a tiny one, 60 for a small one and
  200 for a big one. A big one also gets more barns.

## Round 5 (user, 2026-12-03)

"for steel mill, coal mine and oil refinery, they look a bit suffocating and too regular, but the land area they take up is
fine. can you desaturate them a bit? and maybe place less things on a strict grid? overall i want less things going on
also the oil wells have always been a pain, realistically you cannot build through them so they should be an enclosed area
like any other industry instead of giving you fake "empty land" between them"

- Redrawn: the steel mill, coal mine and refinery keep their land with far fewer buildings, moved off the tile grid, with
  open yard between them. Their colours are pulled toward grey within the game's palette, 35% for the mill and the mine and
  50% for the refinery. All three sizes get this.
- The refinery's bands become a fixed grey-blue. Today each refinery takes its own colour from `colours_elton`.
- Oil wells are one fenced yard, and every tile in it belongs to the industry.
- A nudged piece needs open yard beside it, since its picture reaches over the tile's edge.

## Round 6 (user, 2026-12-03)

"yeah much better, and yes the other ones were fine"

"yeah growing should turn them physically bigger too"

- All three sheets of site drawings are signed off, at the sizes in Round 4.
- An industry that grows gets a bigger site. It takes its type's next drawn size over its old tiles, on whichever side has
  free land, and keeps the old site while there is none. It never shrinks. A farm grows by its fields, and its buildings
  stay as founded.

## Round 7 (user, 2026-12-03)

"either way we want the giants to distribute all over the country"

- Agreed: a factory's size limits what it works a day, and the limit comes from what people buy. So a small one serves the
  towns near it, and the giants supply the whole country.

## Defaults

- The two giants of a type stand at least a third of the map apart, so each player can build around one.
- Giants are placed before the other industries, while big flat sites are free, and keep their type's region
  ([industries-by-region.md](industries-by-region.md)).
