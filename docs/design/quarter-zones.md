# Quarter zones
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Where a town lays its quarter tiles ([quarter-tiles.md](quarter-tiles.md)) and how they last in play. The quarter
list per settlement is on [world-generation-for-reach.md](world-generation-for-reach.md) Quarters.

## Asked (user, 2026-11-11)

- "i'd prefer clearer zoning like in the real world where a warehouse district stays mostly a warehouse district
  because nobody really would want to live there." Zones over a swap after the fill, since a swap leaves quarters
  fixed at their first size and lets growth put homes in their gaps and on a cleared hall.
- A town that grows in play gets new zones at its edge as it crosses a size step, the way real cities zone a new
  estate, rather than stretching old zones. The warehouse district faces the biggest neighbour.

## Agreed

- A zone is a box per town with a kind, saved. Green strips become one zone kind in the same list, still laid by
  `LayGreenStrips` with the skeleton and kept clear of houses and roads.
- One laying rule covers generation and play. When a town's residents cross a step, it gets that step's zones at its
  edge at that moment, on open land by a main road, or by its outermost road where it has no main road. The fill
  crosses the steps as towns grow, so older zones end near the centre and newer ones farther out. With no room the
  town tries again each month.
- Steps:
  - 300 residents: allotments, 2 to 4 plots.
  - 3,000: a warehouse yard of 2 or 3 halls, allotments of 4 to 6 plots, a sports field.
  - 10,000: a warehouse district of 4 to 8 halls on the main road facing the biggest neighbour (by target while
    generating, by residents in play), and the works quarter, the works with 12 to 20 rows round it.
  - Every 10,000 after that: one more zone, in turn allotments, a sports field, a warehouse district.
- The works quarter is laid only while generating, since nobody builds a 1900s works in play. A town crossing 10,000
  in play gets the warehouse district alone.
- Inside a zone growth builds only the zone's kind or leaves the plot empty. In a works zone the homes are rows, with
  backyards behind them by rule B. The player can build anything in a zone, as on a strip, and a plot left empty gets
  the zone's kind again. The works and the pitch are placed when their zone is laid. Streets in warehouse and works
  zones follow the normal growth rules.
- Hamlets and satellites founded in play get zones by the same steps. A save from before zones loads with every step
  its towns passed counted as done, so old towns get no flood of zones.
- Cemetery, park square, old centre and dock quarter have no tiles yet and wait for their own art.

## Built

- Built 2026-11-11 (jgrpp `src/peeps/peep_zone.cpp`, commits 16fd85df57 4de694abaf e53fb20421 617f51b31e
  01e4a0d46a e47c0e5ceb d0835cb471 2a18ea9605 2c84f84505 9459ad60ce fc0e0067fb 3b09c5446a). Zones are one list, `_town_zones`, with the strips as kind Green, and the steps a town has
  laid are the mask `Town::zone_steps`. A step is laid only when an enabled house type of its kind fits the climate, so without our
  sets only strips are laid.
- Site: main roads past the core first, nearest first, then the other streets, outermost first, out to 1.5 times the
  thin radius plus 12 tiles. A site's first tile needs 4 of the town's house tiles within 3 tiles, and every tile of
  it must lie within 6 tiles of a house of the town outside zones (`ZONE_OUT_REACH`), so a street the site lays never
  runs out into the fields. Asking for 4 houses at both ends instead pushed zones into gaps and stalled growth.
- Facing: a row, hall or the works fronts the side its `peeps_front/*` badge names ([quarter-tiles.md](quarter-tiles.md)
  Build notes). A row or hall fits a plot only with road along its whole front. A zone faces the side its street runs,
  stored with it when laid (`TownZone::front`, saved from v58), so a road later built along its back never turns it.
  Each plot takes the zone's side first, then the others in SE, SW, NE, NW order, cut only after the NewGRF build check
  so a side every type fails yields. In a rows zone only a plot fronting road on the zone's side takes a row, so a box
  ending beside an older road keeps backyards behind its last rows.
- Sites lie on any side of a straight run or of a dead-end street the zone lays. No zone street goes where the town
  may not build roads or on a main road's line.
- Shapes: a district is a block, two lines of halls facing each other across one street, about half on each side,
  else one line. Facing the biggest neighbour outranks the shape: a block facing it, a line facing it, a block anywhere,
  a line anywhere, each from 4 to 8 halls. A works quarter is two-sided: rows line both sides of its street, the works
  in the middle of one side, backyards behind the rows, half as long as one line, else a one-sided line.
- Laid whole: allotments, the pitch, and the works with its rows and backyards (a plot fronting the zone's street gets
  a row, the others a backyard by rule B). Halls grow while generating, a plot still empty at the fill's end takes its
  hall then (`FinishTownDistricts`), and in play a district is laid whole. Laid whole in the fill they cut seed 1's
  port from 0.94 to 0.56 of target, and after the street-end fix seed 11's second city to 0.74. Grown in play a
  district sat at 0 of 12 halls after its town grew 56%, since growth never walked its street.
- While generating no town road or bridge end goes on a hall plot that has no hall yet, and a hall there skips the
  layout's street check, so growth streets no longer cut a district before its halls stand.
- Zone houses laid while generating stand complete, since a quarter from long ago is not half built. The street-front
  "hedges" in the first pictures were rows still building.
- Roads keep out of Green, Allotment, Pitch and Works zones and cross Warehouse and Rows by the town layout. A house
  on a zone plot comes from `TryBuildZoneHouse`, only of the zone's kind, and growth never levels a pitch or works
  tile. `peeps_check` counts zone tiles holding another kind.
- A step with no room retries every 100 residents in the fill, once more at its end, then monthly in play.
- A resort's promenade is a zone kind outside the steps, laid and grown by its own rules ([hotels.md](hotels.md)
  Resort hotel zone). Town roads keep off its plot rows, and growth there builds only hotels.
- Measured on hilly seeds 1, 7 and 11 with our sets and the four-way art, against the first zones build and base (no
  zones):
  - Works quarters: 2 of 2, 3 of 3 and 1 of 1 cities past 10k, all two-sided. First zones: 3 of 3, 3 of 3, 1 of 2.
  - Rows built: 68 of 68, 87 of 90 and 28 of 30 zone tiles, where town roads cross backyard plots. First zones: 209 of
    225, 202 of 214 and 74 of 80, in one-sided lines.
  - Districts: every one laid while generating is a block.
  - Farthest zone tile from a house of its town outside zones: 6, 6 and 4. The first zones build reached 22.
  - Fill: 3.4, 2.2 and 3.1 s, against 3.3, 2.8 and 2.2 s first zones and 3.9, 3.3 and 3.0 s base. Whole runs: 7.1,
    6.0 and 7.1 s.
  - Lowest city against target: 0.53, 1.00 and 0.49, against 0.72, 0.93 and 0.50 first zones and 0.90, 0.92 and 0.51
    base. Steps waiting: one village on seed 11. Zone tiles off: 0. Every row and hall fronts a road.
  - With 4,800 idle steps (d0835cb471) the lowest city is 0.72, 1.00 and 0.85, at a fill of 4.7, 2.9 and 5.2 s.
- Zones cost growth in hemmed cities only through the growth walk, which ended at the first street end it could not
  extend ([roads-town-streets.md](roads-town-streets.md) Slice 1). In seed 1's port and third city and seed 6's second,
  most idle walks ended at a few such ends near the centre. Fewer than a tenth ended within 2 tiles of a zone.
  Zones changed which ends trapped walks, so moving them only moved the shortfall: no zone fronting a main road lifted
  seed 1's third city and seed 6 to 1.00 but dropped seed 1's port from 0.84 to 0.58.
- Since walks turn back at such ends (jgrpp f4f7d58b69), every city on the 9 hilly seeds (1 to 8 and 11) reaches its target,
  with zones and without, where the lowest averaged 0.90 and 0.95 before. Fill 2.8 s with zones and 2.7 s without,
  against 3.8 and 3.1 s. At 1,600 idle steps seed 1's third city falls to 0.60 without zones and seed 6's second to
  0.82 with them, so 4,800 stays.
  - Seed 42 without our sets lays no zones: fill 3.0 s against 2.9 s on the first zones build. Bench 9.1 s.
- Measured 2026-11-11 on the 9 hilly seeds with the four-way works (jgrpp 2a18ea9605 to 3b09c5446a), against f4f7d58b69:
  - Lowest city against target: 1.00 on every seed, as before. The facing order alone (with the front changes) left
    seed 1's port at 0.98, and halls laid whole dropped seed 11's second city to 0.74. Fill 2.7 s average against 3.0 s.
  - Districts: 16 blocks facing the neighbour, 4 lines facing it, 1 block elsewhere, none a line elsewhere. Before, every
    district was a block, some on the far side of town.
  - District halls standing at the fill's end: 107 of 108, against 110 of 115. No hall plot holds a road. Seed 7's
    third city holds 3 and 2 halls of 3 and 2.
  - Rows and backyards: 658 of 684 rows-zone tiles, against 659 of 664. The misses are back plots growth roads crossed.
  - Seed 42 without our sets lays no zones: fill 2.8 s.
- Zone houses grown in the fill stand finished (jgrpp 244ec4a795), as those laid with their zone do, where they took the base game's 1 in
  7 chance to stand unfinished and a district could start with building sites. Lowest city still 1.00 on the 9 seeds.
- A street no longer aims at a tile roads keep out of (an empty hall plot while generating, a green strip, a station
  ring), and the join search skips them, so a side street there becomes a house try and a refused street turns back
  (jgrpp a076eb4673). A bare street whose join fails turns back too, and a hall plot is never levelled tile by tile.
  Lowest city 1.00 on the 9 seeds, fill 2.6 s average.
- Each zone stores the side it fronts when laid, so a road along a box's back edge no longer ties with its street, and
  a hall plot still empty at the fill's end takes its hall (jgrpp f9780e3c65). On the 9 seeds every hall plot of districts
  and yards holds a hall (908 tiles), where 1 of 108 district halls was missing before. Rows and backyards fill 658 of
  678 plots, the works 21 of 21. Lowest city 1.00, fill 2.6 s average.
- Public roads, built as the deity after the fill, skip tiles town roads keep out of, bridge and tunnel spans too
  (jgrpp f9780e3c65). With them on, seeds 1, 7 and 11 build the same network and put none on a zone or strip with or
  without the check, so it only guards.
- A hemmed city's idle walks cost little. With throwaway targets of 80,000 to 100,000 on seed 1, two cities stopped at
  50,485 and 46,053 residents after 0.22 and 0.28 s of idle steps.
- Play: on seed 11, `peeps_zones next 12` lays a block of 5 halls, 3 and 2 across a new street, finished in 3 months.
- Pictures at normal zoom: `art/worldgen/zones_works.png` (seed 7's first city, its works and two-sided rows) and
  `zones_play_district.png` (seed 11's town 12, the block laid in play) and `zones_district_generated.png` (seed 7's
  third city, its block laid in the fill).
- When a save gains our sets, its towns lay at once every step they skipped while its kind was missing. Only test
  saves do that.
