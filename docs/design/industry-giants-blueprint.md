# Industry giants: blueprint

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

How the parts of [industry-giants.md](industry-giants.md) fit, written before the build (2026-12-03). The design page
says what was agreed. This page says which part owns each rule and each place two parts meet. Code that needs a change to
this page waits for the change. Paths are under `jgrpp/src` unless they name a set or `tools/`.

Two critic rounds (2026-12-03) are answered in the tables below. The second one found the factories' work limit wrong in
its structure, since it came from what suppliers make while buyers set how much a factory works. The user then agreed that
a factory's size limits what it works a day, so small ones serve the towns near them and giants ship all over the country.
The limit now comes from what people buy.

## Terms

- A sized type is an industry type whose set gives it the `peeps/site_sizes` badge. It has exactly 3 layouts, in order of
  size. The size of an industry is its `selected_layout`, so no size is saved beside it.
- Three roles, read from the type: a farm plants fields, a maker has a production rate and no fields, a factory has no
  rate.
- Share: how much an industry works against its type's table, in 256ths. A maker's or farm's share is its rates over the
  table rates. A factory's is a new saved `Industry::work_share`.
- n is how many industries of a type map generation draws today. Only generation reads it.
- Work limit: the tonnes of all inputs together that a factory works a peep day at most, its type's table limit times its
  share.

| Role | Types | Founding share, small, middle and giant |
|---|---|---|
| Maker | coal mine, iron ore mine, oil wells | 0.6, 1.5 and 4 |
| Factory | steel mill | 0.5, 1 and 3.3 |
| Factory | plastics plant | 0.5, 1 and 4 |
| Factory | refinery, household goods, furniture | 0.5, 1 and 5 |
| Factory | dairy, abattoir | 0.5, 1 and 6 |
| Farm | dairy, arable and mixed farm | tiny 1/8, small 1/2, big 1 2/3 |

- A size's threshold is the geometric mean of its founding share and the next one's (a small maker grows at 0.95, a middle
  one at 2.4). So the site a player sees is the drawn size closest to its output.
- The top share is 1.5 times the giant's founding share. No growth passes it.

## Cases

Generation, on a 1024 map:

| # | Case | Result |
|---|---|---|
| G1 | a maker type with n = 25 | 2 giants, 3 middle (n/8) and about 21 small, total share n |
| G2 | a factory type with n = 10 | 2 middle (n/5), the rest small, total share n. 2 giants for the steel mill, 1 for the others, by G12 |
| G3 | a factory type with n = 19 | 2 giants, 4 middle and about 10 small, total share n |
| G4 | a farm type with n = 28 | 6 big farms (n/5), the town farms of G5, the rest small |
| G5 | each town | 2 tiny farms at its edge, of types drawn by their odds, never 2 of one type |
| G5b | a town with no plains in reach | no tiny farms |
| G6 | two giants of one type | at least a third of the map apart |
| G7 | no site that far apart | the distance halves, then goes |
| G8 | no site for a giant at all | its share goes to small sites |
| G9 | another map size, or n under 10 | 2 giants for each 1024 x 1024 of map, rounded, none when n is under 10 |
| G10 | oil wells on islands too small for a giant | as G8 |
| G11 | a type with no badge | one random layout, as today |
| G12 | giants that would hold over two thirds of n | one giant fewer, until they hold less |
| G13 | a small or middle factory or mine founded where its next size has no room | up to 6 other sites are tried, the last one stays |

In play:

| # | Case | Result |
|---|---|---|
| P1 | a prospected, council, script or random founding of a sized type | the small layout, and no other is tried. A funding player picks ([fund-window.md](../ui/fund-window.md)) |
| P2 | the scenario editor | any layout, as today, at its size's founding share |
| P3 | a farm founded in play | the small layout, never the tiny one |
| P4 | the builder's monthly count | an industry counts for its founding share, a tiny farm for 1/8. Forced builds and last-of-type checks keep real counts |

Growth of the site (makers and factories):

| # | Case | Result |
|---|---|---|
| S1 | a site whose share passes its threshold, free land round it | it becomes the next layout over its old tiles |
| S2 | land free on one side only | it grows to that side, if its next layout reaches that way (the coal mine, plastics plant, furniture factory and abattoir grow along one axis only) |
| S3 | a station, road, track, house, object, living field or other industry on every side | it stays, its output still grows, it tries again next month |
| S4 | new tiles on a slope, or at another height than the old site | that position is refused, since only map generation levels ground |
| S5 | a trade partner inside the gap after growing that was outside it before | that position is refused |
| S6 | a middle that grows | it becomes the giant layout |
| S7 | a giant | never grows further, its output still may, up to the top share |
| S8 | a site whose share falls | stays |
| S9 | a site with a station beside it | the station still reaches it and keeps the player's cargo switches, and a station near the new edge gains it |
| S10 | an industry at the map's edge | positions off the map are refused |
| S11 | a site whose crew is on shift, cargo waiting and stock held | all unchanged |
| S12 | the look on the day it grows | every tile is finished, so no half building shows |
| S13 | the magic bulldozer cheat on | growing never deletes the industry, since its own tiles are not cleared |

Output growth:

| # | Case | Result |
|---|---|---|
| R1 | a maker or farm that sold over 80% last month | its rates rise 5%, rounded at random |
| R2 | a factory that worked over 80% of what its limit lets a full crew work last month, so a summer of holidays does not stop it | its share rises 5% |
| R3 | a maker or farm whose buyers hold a product back, or any industry at its top share | unchanged |
| R4 | a site served well all along | middle after 7 to 9 months, giant after 19 to 25 more. A month is about 1.3 hours of play |
| R5 | a maker or farm that sold less than R1 asks | today's monthly roll, down only |
| R6 | a factory that worked less than R2 asks | its share stays. It closes by today's rule, after years without work |

Factory work limit:

| # | Case | Result |
|---|---|---|
| L1 | deliveries under the limit | worked as today |
| L2 | deliveries over it | worked at the limit, the stock fills, the intake closes as today |
| L2b | an input that spoils (milk, livestock) | its need never passes the limit, and its room is 3 days of the limit |
| L3 | a factory with one input, or any-input ones such as the dairy | the same limit, over the total of what it works |
| L4 | a product nobody buys | the crew works less, so the factory does not grow |
| L5 | a main input with others waiting for it | the limit covers all inputs together |
| L6 | the jobs of a factory | its figure times its share |
| L7 | the limit under the 25 t base pace | the limit wins, so a small dairy has a small warehouse and a small need |
| L8 | what it can make, as its suppliers and buyers see it | never more than the limit makes, over all inputs together |

Farms:

| # | Case | Result |
|---|---|---|
| F1 | a tiny farm with no stop | never fades, never closes |
| F2 | a tiny farm served well | grows to the small farm's share and stops |
| F3 | a town growing round a tiny farm | takes none of its fields |
| F4 | the site of a farm | needs open land for the fields its founding size has (15, 60 or 200) |
| F5 | a tiny farm beside the town's other farm of the same type | allowed, a town holds one of each farm type and one tiny one of each |
| F6 | a farm that grows or shrinks | its fields follow, its buildings stay as founded |
| F7 | a player bulldozing a tiny farm's last field | it keeps its founding share, stays open and replants at the next chance |
| F8 | a player bulldozing a bigger farm's fields | as any farm's today |

Left out: stores, power stations, sand pits, forests, fishing, cotton and the other spread types, which keep their
layouts. Greenhouse clusters, which are a placing rule of their own and wait for a later step. Vanilla industries, since
every game runs our sets. Old saves, which hold no work share.

## Parts

- A1 Sizes (new `industry_sizes.cpp`). Owns the role, the founding share table, the threshold, the top share, the founding
  layout, the growth order and the plan of how many of each size a type gets. Every other part reads it.
- A2 Generation (`GenerateIndustries`). Draws how many of each type as today, asks A1 for the sizes, places all giants
  first, then the rest.
- A3 Founding (`DoCreateNewIndustry`). Sets the rates or the work share from the share it is given. The one place a share
  is written at founding.
- A4 Growth (new `industry_growth.cpp`). Once a month: output growth first (R), then the site (S).
- A5 Placing tiles. One function swaps or places a layout, called by founding and growth. It clears only tiles the industry
  does not own, and ends old animations on tiles that change picture.
- A6 Factory limit (`peeps/peep_crew.cpp`). `WorkLimit(industry)` is the one limit. Two places apply it: `StockPace` caps
  each input at it, and `StockWork`, the one function that says what a crew works of each input, scales all inputs together
  under it. The work hour, can-make, the warehouse, the need and the jobs all read those.
- A7 Farms. `FarmMinRoom`, the town farm rules in `industry_fields.cpp`, and the production change.
- A8 Builder counts (`IndustryBuildData`). Weights are founding shares.
- A9 The set. `industryset/tools/site_layouts.py` holds the signed-off layouts as data, and `industryset/tools/firs_import.py`
  writes them into the types' `.pnml`. Owns every picture and the order of the layouts.

## Joins

- Layout to size (A9 and A1). The set's build fails when a sized type has other than 3 layouts, or when a smaller layout
  does not fit inside the next one. So the engine never holds a size without a drawing.
- Old site inside the new one (A9 and A4). Each position A4 tries puts every old tile under a new tile. The set's check
  proves at least one position exists for each step, on each type.
- Picture to place (A9 and A5). Each redrawn type (steel mill, coal mine, refinery, oil wells) has one tile. Its picture
  follows the layout number and the tile's place in the site, so growing redraws it with no new tile numbers.
- Growth to the location cache and town (A4). Growth skips the town, region and same-type spacing checks, keeps the old
  town, and rewrites the cache entry, which also holds `selected_layout`.
- Tile checks on growth (A4). Free tiles, the ring, the trade gap and the slopes, with the industry's own tiles counted as
  free and its own ring not counted.
- Growth to stations (A4). After the swap the industry runs `PopulateStationsNearby`, and `SettleStopTrades` runs only for
  stations it newly reaches, so the player's cargo switches stay.
- Growth to the crew (A4). `crew.tile` stays valid since every old tile stays an industry tile. The roster and the seats
  follow the jobs at the next peep midnight, as for a rate change today.
- Limit to work (A6). One crew hour covers all inputs (`WorkPeepIndustryStock`), so the limit scales that hour. No input
  has a limit of its own.
- Limit to room and need (A6). `StockPace` is `min(max(delivery average, base pace), limit)`, and `PeepIndustryNeed` is
  capped at the limit. So the warehouse and the suppliers' need follow the limit.
- Share to jobs, limit and fields (A1). One share read by `IndustryShare`, so the crew, the limit, the fields and the
  growth step cannot disagree about how big an industry is.
- Tiny farm to its protection (A7). `IsTownFarm(industry)` is the tiny layout of a farm type. The closure, the decrease,
  the growth stop, the field loss and the town's field rule all ask it, and nothing else is saved.
- Towns and the one-per-town rule (A2). `FindTownForIndustry` takes the layout being founded and compares an entry of the
  town's industry cache only with the same farm class, from the `selected_layout` the cache holds.
- Growth to the two lists of industries (A4). The town's cache and `Industry::industries` both hold `selected_layout`, so
  growth takes the industry out of both before the change and puts it back after.

## Data

| Part | States | Inputs |
|---|---|---|
| A1 size of an industry | 3 | `selected_layout`, 3 layouts |
| A1 role | 3 | field flag, production rate |
| A1 founding share | 9, one per size and role, and one giant share per factory type | type, size |
| A4 growth | 5: too small a share, giant, no position, position found, farm | share, size, map |
| A6 limit | per factory | `work_share`, the type's tonnes a day |
| A7 farm rules | 2: town farm or not | `selected_layout` |

- The type's limit at share 1 is one new column in `CREW_FIGURES`, per peep day like `PRODUCER_DAILY`, a real day's
  amount. It is the inputs 250,000 people's use needs a day, with 30% slack, over the type's average n on
  seeds 1 to 7. Step 3 checks them against a year of play.

| Type | What 250,000 people use a day | Inputs it takes | n | Limit |
|---|---|---|---|---|
| Dairy | 75 t of dairy products (300 g each) | 75 t | 22.6 | 5 t |
| Abattoir | 50 t of meat (200 g each) | 83 t | 21.6 | 5 t |
| Refinery | 250 kL of petrol (1 L each) | 333 t | 20.0 | 22 t |
| Household goods | 25 t (100 g each) | about 65 t, half of it steel | 14.1 | 6 t |
| Furniture | 12.5 t (50 g each) | about 38 t, half of it wood | 16.9 | 3 t |
| Steel mill | about 72 t of steel, for goods, furniture and new homes | about 130 t | 16.4 | 12 t |
| Plastics plant | about 20 t of plastics and rubber, for goods | about 33 t | 11.6 | 4 t |

- A giant steel mill's warehouse holds about 4 days, since `WAREHOUSE_MAX` caps it. That is enough.
- Save: `Industry::work_share` (16 bits) and `Industry::month_worked` (kilograms worked this month, 32 bits), in `XSLFI_PEEPS` version 2,
  claimed in [peeps-save.md](../peeps-save.md). The standing save is rebuilt.
- Randomness: generation and growth draw from `Random()`, as founding does, on every client alike.
- Tile numbers: the redrawn types take one each in place of today's 24, so the 86 free ones stay free.

## Invariants

- I1 every sized industry's tiles are exactly its selected layout's tiles. Check: `peeps_sites check`, each month.
- I2 the share holds in what it drives: jobs, the most worked in a day and the field count are compared with the share by
  `peeps_sites check`, each from its own reading.
- I3 no ring blocker in a grown site's ring. The `peeps_check` scan of
  [freight-stop-reach-blueprint.md](freight-stop-reach-blueprint.md) covers it.
- I4 after generation each sized type's total share is within 10% of n, no two giants of a type closer than G6 unless G7
  applied, and each town with plains holds its tiny farms. Check: a scan on seeds 1, 7 and 11.
- I5 a tiny farm's output never falls below its founding share. Check: `peeps_sites check`.
- I6 each tile of a grown site keeps the walk zone marks, checked by the existing walk zone check.

## Skeleton

- Step 1, every rule crudely through the real game. The layouts in today's plain tiles, sizes, generation, growth, limit,
  farms, builder counts. A test command `peeps_sites` founds a type at a size, sets its share, grows it, prints its tiles,
  and one scene per row of S, F and R runs through it. One screenshot of each sized type at 3 sizes, and a fresh map of
  seed 1 for G1 to G11.
  - It also counts, on seeds 1, 7 and 11, how many small sites have a position to grow into. Under half means levelling
    reaches further.
  - It founds a steel mill at its top share, 1,485 jobs, to check the rota takes them.
  - It counts, per type, how many sites meet R1 or R2 in a year of play.
- Step 2, the drawn sites. The calmer tiles and softened sheets, each shot beside the signed-off sheet.
- Step 3, the balance. The tonnes a day measured, the jobs totals compared with today's, the giants' staffing, the money
  lines re-measured on the rebuilt standing save, a line in the industry window for the most it works a day.
- Step 4, docs, `features.html`, `regress.sh`. No text in the sets quotes an industry's output.

## Checked in game

2026-12-03, on the `giants` branches:

- All 13 types found all 3 sizes, and every site looks like its signed-off drawing, colours included
  (`peeps_sites shoot`). The arable and mixed farms had no sheet, and look like the dairy farm's.
- Fresh maps of seeds 1, 7 and 11 pass G1 to G11 (`peeps_sites check`). Two giants of a type stand 355 to 938 tiles
  apart. Seed 1 has no plastics giant, since it wants only 7 plants.
- 89 of 97, 99 of 103 and 92 of 95 towns have 2 tiny farms.
- 128 of 137, 115 of 130 and 150 of 181 sites have room for their next size. Oil wells on islands have the least.
- Every scene of S, F, R and L passes on a played save. Growing sites there took nothing built and no station lost one.
- A steel mill at its top share takes 1,485 jobs, and `peeps_check` stays clean through a year of play.
- That year grew 2 farms and worked 1 factory to its limit, since PeepsAI runs few freight lines.
- Fed and fully staffed, each factory type at each size works 95 to 99% of its limit in a month and never more (L2).
- The industry window says how much a factory processes a day at most.
- Jobs against one table figure per site: steel mills 3,630 (3,300 before), coal mines 2,880 (3,000), iron ore mines
  1,719 (1,320), refineries 1,700 (1,300), household goods 1,200 (1,300), abattoirs 920 (760), furniture 780 (840),
  plastics 700 (550), dairies 400 (280). The three sized farm types fell from about 2,160 to about 870.
- Money over a year of play on the standing save, PeepsAI's companies, before and after the giants. Freight trucks
  earned 8,195 (5,271 before) and cost 94,120 (78,881), both with 17 vehicles. Buses earned 2,465,900 (2,447,747) and
  coaches 416,807 (441,155). Freight lost money before too, since PeepsAI runs few lines, so no price changes follow.
- A giant fills its jobs only once a company runs people there. Before that, outside crews hold it at a quarter of its
  output, like any industry. The biggest steel mill has 23 of its 1,485 workers after that year.
