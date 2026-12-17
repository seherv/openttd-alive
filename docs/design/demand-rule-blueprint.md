# One demand rule: blueprint

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

How the parts of the agreed B in [linked-production.md](linked-production.md) Opening need fit, written before the build
(2026-12-10). Diagram: [demand-rule.html](demand-rule.html). Every taker orders what its buyers need plus a refill
toward its stock length. The hourly survey hands each supplier its share of its buyers' need, and a plant orders input
for that share. A by-product follows a rule of its own ([slop.md](slop.md)).

## Cases

Survey rows run on synthetic surveys (`peeps_demand test S<n>`). S10, S12, S16 to S19 check the stop walk and the power
pass, so they run on a scratch save like the crew, shelf and tank rows, with asked and stock set by the test
(`peeps_demand test C<n>`).

| Row | Setup | Expected |
|-----|-------|----------|
| S1 | One fed plant, its buyers need less than its input pool | asked = need |
| S2 | Empty plant, fed, sole supplier | asked = need, rate 0, so it orders input at once |
| S3 | Plant with no input line, sole supplier | key 0, asked = need from the headroom split, its input line shows the need |
| S4 | Two fed plants, keys past the need | split by key |
| S5 | Giant on a small farm, small plant on a big farm, need past both keys | each asked its key, the rest by headroom |
| S6 | Buyers need none | asked 0, NoNeed |
| S7 | Houses take the cargo | asked = capacity |
| S8 | Mine with half its crew | asked at most capacity, rate at most can-make |
| S9 | Ore, steel mill, goods factory, stores | goods key waits on steel's, the pass ends in chain depth plus one rounds |
| S10 | Supplier sharing the taker's only stop | no share (as T8) |
| S11 | Refinery whose only petrol buyers are depot tanks | asked = the tanks' need |
| S12 | One depot tank in the catchment of two stops on one network | listed once, its need counted once |
| S13 | Supplier S serves T1 with A and T2 with B, both pools equal | S asked its share of both needs, grouped by supplier set |
| S14 | P alone serves G1 and shares G2 with Q of key 0 | P asked up to its key, Q's headroom takes G2's rest |
| S15 | Farm F serves bakeries P1 and P2, farms G and H serve P3 and P4 | F's key splits over P1 and P2 by capacity |
| S16 | A company's coal credit at a power station | listed as a taker, need is the refill to its room |
| S17 | Town between a starved and a fed power station | the fed one is wanted, rows in [where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md) |
| S18 | Town's nearest power station has no coal line, a new line reaches the second | the second's room opens |
| S19 | Bakery needing 5 t, truck stop in N1 with a farm, rail stop in N2 with no supplier | the farm is asked 5 t |
| S20 | Goods factory G1 gets plastics and no steel, G2 gets steel, stores need 10 | G1 key 0, G2 asked its key first |
| C1 | Bakery asked 2.5 t, no grain held | need 2.5 + 35/14 = 5 t, target 35 t, room 52 t, want twice even |
| C2 | Bakery asked 2.5 t, 35 t held | need 2.5 t, want least |
| C3 | Bakery asked 0, no buyers | need 0, room 0, intake closed, line says no buyer |
| C3b | Bakery asked 0, its 3 stores supplied by another bakery | as C3, line says its 3 stores are supplied |
| C4 | Dairy asked 1 t, milk spoils in stock | target 3 t, room 3 t with no 52 t floor, a 20 t load waits aboard |
| C5 | Furniture asked, wood out, steel held | steel waits, wood still asks at least its share |
| C6 | Steel mill, coal arrives first, no ore | ore asks at least its share from the first hour |
| C7 | Dairy, an any-input plant, gets only beans | beans cover the whole asked |
| C8 | Refinery asked chemicals only | oil flow from the larger product, petrol made as by-product |
| C9 | Asked past the size limit | need held to the limit |
| C10 | Power station wanted 10 t, then 1 t with 140 t held, then 0 | room 140 t, 52 t, 0. At 1 t need 0 until 28 t, the intake reopens at 26 t |
| C11 | Platform oil asked half its key, then 0 | fuel flow 0.5 t, burn 0.5 t, field holds. Then burn 0, fuel room 0, field holds |
| C12 | Platform oil asked past its key | fuel flow 1 t, no more |
| C13 | Platform holding less fuel than the day's burn | burn fails, field falls |
| C14 | Platform food | need eats plus refill to 14 days, room 14 days, no floor |
| C15 | Fish farm fish asked | grain flow 1.2 times the fish asked within its key, burned hourly at the rate. Slop shares it ([slop.md](slop.md) B14 to B17) |
| C16 | Grocery bread, milk, protein, vegetables | need use plus refill, own room and warehouse 3 days |
| C17 | General store goods, clinic medicine, petrol station fuel | 7, 7 and 14 days |
| C18 | Builders' yard | wood 14 days, steel and glass 7 |
| C19 | Restaurant kitchen | 3 days of tasting use |
| C20 | Depot tank averaging 2,000 L a day, 50,000 L size, empty | need 2,000 + 28,000/14 = 4,000 L, room its size |
| C20b | Depot whose trucks fill 20,000 L every 10 days | the average moves a quarter a day, need never jumps to 10 days' use |
| C21 | Freight on call to a dairy at 1 t a day | low below 2 t, two days of the flow |
| C22 | Input lines | "for 3 stores", mixed "for 4 buyers", "for 2 fuel tanks", "for towns", refinery oil names petrol's buyers |
| C23 | Save and load | asked and buyers kept, an older save starts at 0 until the first pass |
| C24 | Bakery, bug farm, glass, textile, clothing, pharma | "Processes up to N t a day" shows |
| C25 | Bakery, target 35 t, room 52 t, a load fills it to 52 t | intake closes, reopens at 26 t |
| C25b | Plant with no buyer, intake closed, a buyer reaches it mid-day | intake opens at the next rate pass, seen in the fish farm scene's window |
| C26 | Furniture asked A, only wood and steel arriving | work splits the limit 2 to 1 by their flows, steel never runs dry first |
| C27 | Every enabled plant type | each input feeds each product another input feeds, as the even capacity split assumes |

Left out:
- Types with no `CREW_FIGURES` row come only from other sets, which no game uses.
- Takers with different supplier sets that compete for one supplier split by scaling, not by a best flow. The refill
  moves the shares over days, and S14 checks the plain case.

## Parts

- Stock days (`peep_crew.cpp`, `PeepStockDays(cargo)`): a label table, as the diagram.
  - Fresh 3: milk, eggs, vegetables, fish, dairy, meat, bugos, bread, livestock.
  - Made 7: goods, clothing, furniture, medicine, glass, steel, plastics, textiles.
  - Bulk 14: all else. Coal, ore, grain, soybeans, sand, wood, oil and fuel, plus chemicals and rubber, which tankers
    carry as they carry fuel.
  - A platform keeps 14 days of everything.
- Survey (`peep_linked.cpp`): takers are industry inputs and fuel tanks (by depot or fuel farm), each listed once.
  Coal credits join with the Open answer. How a need spreads over its networks waits on Open, and until then it splits
  evenly. Per supplier product the survey writes `asked`, `rate`, `buyers` and `buyer_kind` into `PeepLinkRate`.
- The survey copies each plant's ratios, main input and input capacities into its supplier row, so the key pass and
  the split read no map and the S rows split made-up surveys.
- Key pass (in the survey):
  - A raw producer has no input with a ratio into the product. Its key is its can-make.
  - A plant's key is the smaller of its capacity and its supply in. Each upstream supplier's key splits over the plants
    it can serve by their capacity, and the plant's share is turned by its ratios. A main-input plant's supply in is 0
    while its main input's is.
  - A plant's capacity is its size limit turned by the stock plan's mix: the limit over its inputs, times the sum of
    their ratios. So the key, `LimitPace` and the plan agree. A raw producer's capacity is its full crew output.
  - Each round reads the last round's keys over the sorted supplier list, so the result does not depend on order.
    Rounds run until no key changes, at most 8.
- Split: takers group by the set of suppliers that can serve them.
  - Tier 1: each group's need splits over its suppliers by key. A supplier whose tier 1 shares pass its key scales them
    down to it, and the cut goes back to its groups as unmet need.
  - Tier 2: each group's unmet need splits by headroom (capacity less key), scaled the same way.
  - `asked` is tier 1 plus tier 2, so at most capacity. A group whose keys are all 0 goes wholly to tier 2.
  - `rate` splits by can-make over the same groups, at most can-make. It may pass `asked` while stock is held.
- Stock plan (`peep_crew.cpp`, `StockPlan(industry, input)` giving flow, target, room and need):
  - Plant flow comes from the largest product's asked. Each input has a share, the asked over the sum of the ratios,
    so each input brings the same amount. A secondary input of a main-input plant asks its share. The main input, and
    every input of an any-input plant, asks the asked less the other inputs' cover. An input's cover is its delivery
    pace, capped at its share, turned by its ratio. So no input's flow is 0 while its plant is asked.
  - Supply flow: platform fuel and fish farm feed (Supply burn). Power flow: the towns' want noted at this station.
    Platform food: today's.
  - Target = days × flow. Need = max(0, flow + (target − stock) / days), held to the size limit.
  - Room = max(target, 52 t) while flow is above 0, else 0. A platform's room is its target, with no floor, and so
    is the room of an input that spoils in stock (refrigerated cargo and livestock).
  - An intake closes at its room and reopens at half its room. Room 0 keeps it closed. Intakes move after each rate
    pass and at the peep day, so a plant a buyer just reached opens within the peep hour.
  - Want is twice even at an empty stock, down to least at the target.
  - Low, for freight on call, is a stock under `TAKER_LOW_DAYS` × flow.
- Work pace: a plant works its stock at its size limit, shared among the inputs it works by their stock plan flows,
  evenly when all are 0. `AllowedHour` holds it to the rate. `BasePace`, `StockPace`, `PeepSold` and the pace setter go. A platform's and a fish farm's stocks are
  burns, kept out of the plant work.
  - Shares count in 65536ths of a unit a day. In 16ths, a small furniture factory's 1.5 t split four ways lost 8% of its
    limit.
  - The month's worked kilograms count the work toward each input's next unit, so a 4 peep day month never reads a
    unit of each input short or over at the 80% growth check (L2).
- Supply burn (`SupplyBurnDay(industry, input, amount)`): full burn × min(amount, key) / key, 0 at key 0.
  - Platform fuel burns 1 t a day at full oil. Fish farm feed burns 1.2 t per t of fish.
  - The need passes asked, the burn passes rate.
  - The fuel flow is at most 1 t a day whatever the oil asked, and the need at most 2 t, which bounds the loop of
    platform oil, refinery and platform fuel.
- Platform field: rises on a day's full burn, holds on a part burn or while held back, falls when the stock lacks the
  day's burn. A fish farm with no feed in stock, neither grain nor slop, makes half its fish.
- Shelves (`peep_food.cpp`): need = max(0, use + (days × use − stock) / days). Own room, warehouse, yard and kitchen
  room, and the use floors at `peep_food.cpp:1681` and `peep_food.cpp:1705`, use the cargo's days.
- Fuel tanks (`peep_fuel.cpp`, `PeepFuelTankNeed(tank)`): flow is a saved average of what vehicles asked a day, moved
  a quarter of the way each day as `PeepStock::average`. Need = flow plus the refill toward the smaller of the fuel's
  days of flow and the tank size. The tank still fills to its size, as a factory's room
  passes its target.
- Coal credits (`peep_power.cpp`): need = the refill toward the credit room over coal's days. Their flow and their
  place in the stop order wait on Open.
- Power: which stations count a town's want waits on Open.
- Sizes: `day_tonnes` for every type that works stock. Bakery 6, bug farm 4, glass 5, textile 6, clothing 6, pharma 4.
  `_industry_day_tonnes` reads any row.
- Window (`industry_gui.cpp`, `english.txt`): the input line ends with who the need is for. A multi-product plant
  names the larger product's buyers. A plant asked 0 while it has buyers says they are supplied.
- Save (`sl/peep_sl.cpp`): `asked`, `buyers` and `buyer_kind` per product, each tank's use average, sales dropped,
  `XSLFI_PEEPS` 3.
- Tests: `peeps_sold` becomes `peeps_asked`. `peep_sites_cases.cpp:296` and the set-stock pace command set asked and
  rate. `peeps_demand test` (`peep_demand_console.cpp`) runs the rows. C rows found each industry, set what it holds
  and is asked, and read its plan. Rows that need a peep day, a depot between two stops or the Open answer print skip
  with the reason.

## Joins

| Join | Owner | Why both sides agree |
|------|-------|----------------------|
| Survey to crew need | survey | `asked` is written only by `UpdatePeepLinkedRates`, the need reads it and never splits |
| Crew need to survey | stock plan | the survey reads `PeepIndustryNeed`, one hour behind its own `asked` by construction |
| Every stock length | stock days | need, room, want, shelves, tanks, credits, founding keep and yard use read `PeepStockDays` |
| Need, room, want, low, intake, window | stock plan | all read one `StockPlan` result |
| Key capacity and limit | `WorkLimit` | the key's capacity and `LimitPace` call the same function |
| Fuel need and burn | supply burn | one function, asked for the need and rate for the burn |
| Survey to tanks and credits | tank, credit | each lists itself once with its own need, and keeps its own fill |
| Survey to window | survey | `buyers` and `buyer_kind` are written in the same pass as `asked` |
| Town want to power stations | power pass | split by coal supply, [where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md) |
| Window width | window | the widest-line sample carries the longest buyers clause |

## Data

- Factory input states: no buyer, filling, steady, starved, full, waiting for the main input (6). Values: asked, held
  against target, held against room, delivery pace, main input held, intake closed (6).
- Supplier states: unset, no stop, no buyer, no need, making to order, at crew limit, asked while empty (7). Values:
  state (5 kinds), asked, rate, can-make, key.
- Input line: 8 strings today plus a buyers clause of 5 kinds (stores, factories, platforms, fuel tanks, towns) and a
  mixed count. Credits buy only coal, which no plant makes, so they need no kind.
- `PeepLinkRate`: rate 8 bytes, state 1, held back 1, asked 8, buyers 2, kind 1.

## Invariants

- asked at most capacity, rate at most can-make: `peeps_check` each month.
- In a network whose suppliers all serve all its takers, the asked sum is the smaller of the need and the capacity sum,
  less rounding: rows S1 to S8 and `peeps_check`.
- Room 0 exactly when flow 0, platform food aside: `peeps_check`.
- No plant input has flow 0 while its plant is asked: `peeps_check`.
- Need 0 at or past target + days × flow: rows C2 and C10.
- A cargo that spoils where it is kept has stock days at most that place's spoil age: `PEEP_STOCK_DAYS` for a crew
  input, `PEEP_SHELF_DAYS` for a shelf. Checked per type and input when the table is built, so medicine (7 days, kept
  only on shelves) passes.
- No stock length but `PeepStockDays` and `PLATFORM_STORE_DAYS`. Spoil ages, `TAKER_LOW_DAYS` and `STORE_DAYS` are no
  stock lengths: a grep in the step.
- `asked` and `buyers` feed the state digest and the save: `regress.sh` sync.
- The key pass ends within 8 rounds on the standing save: `peeps_check` prints the most.

## Open

- C4: decided 2026-12-11, an input that spoils in stock has its target as room with no 52 t floor, so a big load
  waits aboard instead of spoiling. 3 days of the size limit was turned down: it sizes room by the plant, not its
  buyers.
- Where a need goes: decided 2026-12-10, option B ("definitely B, the proper solution"), a town's power want split
  by the coal each station can get. Rows and parts in [where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md).

## Critic answers (2026-12-10, round 1)

- Tank fill past its target: the tank fills to its size as a factory's room passes its target, and the signed refill
  asks less until the level is back at the target.
- Rate and asked split apart: rate sells what is in hand and asked orders what comes next. Both values show.
- The platform oil and fuel loop: the fuel need is capped at 1 t a day, stated under Supply burn.

## Critic answers (2026-12-10, round 2)

- 1, 2 and 4 repeat round 1 kinds and went to Open "Where a need goes".
- 3, a plant asked for what its main input cannot supply: the key pass reads the main input, capacity follows the mix
  (Key pass, S20).
- 5, reopening on need > 0 undid the hysteresis: an intake reopens at half its room only (C10, C25).
- 6, synthetic rows skipped the stop walk: the listing and power rows run on the scratch save.
- 7, a tank's flow was one day's fills: a saved average (C20b).
- 8, two parts set the input mix: the work shares by the plan's flows (C26).
- Small: medicine passes the spoil check per keeping place, the fuel cap reads flow, a covered plant names its
  supplied buyers (C3b).

## Review answers (2026-12-10)

- A need is held to the whole limit while the key counts the limit over the inputs: the need carries the refill, which
  the work share does not bound, so a refill may order past the key for a few days. Kept.
- An input that skips a product another input feeds would undercount capacity and could stall a main input with no
  ratio: no type in the sets has one, and C27 fails when one comes.

## Skeleton

One step builds every part crudely: the days table, the key pass with both tiers, the stock plan, supply burn, the
field and feed rules, shelves, tanks, credits, the power want, sizes, the save and the window clause.
`peeps_demand test` runs every row, `peeps_sold` becomes `peeps_asked`, and the invariants join `peeps_check`. Then
`regress.sh` at 20 months and one window screenshot of a bakery with its buyers clause, before any number is tuned.
