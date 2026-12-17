# Rules audit 2026-12-02: rules-people

Read-only audit of the rules a resident and a town live by, per [2026-12-02-rules-brief.md](2026-12-02-rules-brief.md).
Code read at jgrpp `peeps` as checked out on 2026-12-02. 6 findings: 2 code, 2 record, 2 decision, none severe.

## Findings

### 1. A boxed street cut through a home makes its residents leave the map

- Places: `docs/design/moving-house.md:140` (Design A: a town that removes a lived-in home for anything but renewal
  sends the people to container homes at its edge) against `jgrpp/src/town_cmd.cpp:3192` (`TryCutBoxedStreet` clears
  the house through `Commands::BuildRoad` at 3214 with no `PeepTownClearing`) and `jgrpp/src/peeps/peep.cpp:587`
  (`OnPeepHouseRemoved`: under `OWNER_TOWN` without a clearing scope every resident runs `MoveOut`).
- In play: a boxed town cuts a side street into the land behind one of its houses (from `GrowTownOwnStep` and the
  planned fill through `CutBoxedTownStreet`). The family in that house leaves the map, their workers drop out of
  their crews, and no container appears. The store, passage, promenade and hotel paths all open a `PeepTownClearing`
  (`industry_cmd.cpp:2592`, `peep_town.cpp:1311`, `peep_promenade.cpp:665` and `:850`), so this is the one town
  clearing that skips it.
- Severity: small. Kind: `code`, region `towns` (our hunks in `town_cmd.cpp`). Open a `PeepTownClearing` around the
  executed road command at `town_cmd.cpp:3215`. Crews that lose the workers are `rules-freight`'s side; the home side
  is mine.

### 2. A university town has no university until 10,000 residents

- Places: `docs/design/town-character.md:46` (generation picks a university town among mid-size river and plain towns,
  and a campus zone holds the university) against `docs/design/universities.md:12` and
  `jgrpp/src/peeps/peep_house.cpp:587` (`STORE_COUNTS`: one university from 10,000 residents, whatever the
  character). `jgrpp/src/peeps/peep_character.cpp:256` picks the character, and its only effect is patience 30
  (`peep_character.cpp:55`). The campus line at `town-character.md:52` has no TODO.md entry.
- In play: the town window of a 4,000 resident town reads University. It has no university, its students ride to a
  city's or stay home, and nothing about it differs from a trade town but a shorter patience.
- Severity: small. Kind: `decision`.
  - (a) A university town gets its university from its founding size, so the name means a place students ride to.
    Cost: one more condition in `StoresDue`, a university in 3 to 8 towns of a 1024 map, more student rides.
  - (b) Keep 10,000 and say on `town-character.md` that the character is only a rider profile until the town grows.
    Cost: a doc line, and the name still promises a building it lacks.
  - (c) Record the campus zone as a `later:` line in TODO.md and keep (b) meanwhile. Cost: a doc line now, the campus
    work later.
  - Pick: (a), since the name is the town's promise and the store code already exists.

### 3. A kid's clinic visit with no stocked clinic in its town is dropped uncounted

- Places: `docs/design/needs-loop-goods-and-clinic-trips.md:53` (clinic visits have no distance limit, and a missed
  visit counts against the town's Clinic share) against `docs/design/weekends-and-summer.md:30` (a kid's errand uses
  only its own town's stores and is left for another day when none fits). Code follows the second:
  `jgrpp/src/peeps/peep_trip.cpp:3088` skips the errand with only `kids_errands_skipped`, no `NoteRideMissed`.
- In play: in a village with no clinic, or a town whose clinic ran out of medicine, every adult's visit counts as a
  miss in the Clinic row and the shortage news, while every kid's visit vanishes. The row reads better than the town
  is, and a player who brings medicine sees kids never ride to it either way. Neither page names the other.
- Severity: small. Kind: `decision`.
  - (a) A kid's clinic visit rides out of town with an adult, like the escort to school, and misses as an adult's
    does. Cost: one exception in `ErrandTown`, kids show in the Clinic share.
  - (b) A kid's clinic visit with no stock in town counts a miss with the cause "no doctor in town" but takes no
    ride. Cost: a `NoteRideMissed` call and a cause line.
  - (c) Keep it and say on the clinic page that kids only count where their own town has a clinic. Cost: a doc line.
  - Pick: (b), since it keeps kids local as decided and makes the row honest.

### 4. School and university staff commute through the summer holidays

- Places: `docs/design/weekends-and-summer.md:60` (summer: kids have no school) against
  `jgrpp/src/peeps/peep_internal.h:274` (`IsPeepWorkday` has no summer test, only `IsPeepSchoolDay` at 297 does) and
  `jgrpp/src/peeps/peep_trip.cpp:291` (`KeepsOfficeWeek` closes schools at weekends, not in summer). No page records a
  reason.
- In play: in July and August the school's staff who are not on holiday still ride to it each workday while no kid comes.
  A player sees morning crowds at a school stop that serves nobody.
- Severity: small. Kind: `decision`.
  - (a) School and university jobs rest in summer as at weekends. Cost: a summer test in `KeepsOfficeWeek`, fewer
    summer commuters.
  - (b) Keep it, as a real school's staff do part of the summer, and record why on the page. Cost: a doc line.
  - Pick: (b), the crowds are small and staff working into July is true to life.

### 5. The town homes step spacing is stale

- Places: `docs/peeps-towns.md:156` ("160 steps 99 ticks apart") against `jgrpp/src/peeps/peep_home.cpp:355`
  (`HOME_STEP_TICKS = 270`, and 160 × 270 = 43,200 = `PEEP_TICKS_PER_DAY`).
- In play: none. A reader timing the shed or refill of one town gets a step 2.7 times too short.
- Severity: small. Kind: `record`. Fix `peeps-towns.md:156` to "160 steps 270 ticks apart".

### 6. Goods and medicine shelves do have a town-wide draw

- Places: `docs/peeps-errands.md:25` ("Goods and medicine shelves have no town-wide use, only fuel does") against
  `jgrpp/src/peeps/peep_food.cpp:1756` (`StepTownWares` runs `DrawFoundingPart` on every ware shelf, goods and
  medicine included; only the growth share at 1750 is fuel alone), as decided in
  `docs/design/town-needs-everyone-buys.md`.
- In play: none. A reader expects a goods shelf to drain only by shoppers and misreads its daily fall.
- Severity: small. Kind: `record`. Fix `peeps-errands.md:25` to: the founding share draws every ware each day, the
  growth share only fuel, since shoppers above the founding size take goods and medicine on their trips.

## Stale lines that later dated decisions settle (not findings)

- `needs-loop-goods-and-clinic-trips.md`: shop walk of 16 tiles, now 20 (`SHOP_WALK_TILES`).
- `tourism-and-long-trips-step-a-stage-4.md`: hotels from 2,000, guesthouses from 300 since `hotels.md`.
- `hotels.md`: centre only, further out decided 2026-11-19 on the same page.
- `needs-loop-groceries-and-shopping.md`: only residents above founding use stock, replaced by everyone-buys.
- `peep-ages.md`: a kid with no school stays home, replaced by step 4 (rides to another town's school).

## Sibling checks

| Rule | Sibling | Holds | Page |
|---|---|---|---|
| Errand by age | adult, retired, student: any town; kid: own town only | yes, decided | weekends-and-summer.md:30 |
| Clinic miss by age | adult counts, kid uncounted | no (finding 3) | needs-loop-goods-and-clinic-trips.md:53 |
| Class miss by age | kid and student felt 3 days in a row, then quiet | yes | peep-ages.md, universities.md |
| School with none in reach | kid: none in any town stays home; student: studies elsewhere | yes, decided | universities.md |
| Missed ride cost by trip | work, class, shop, goods, clinic, meal, family, outing all hit mood and shares | yes | town-mood-step-a-stage-5.md |
| Stranded day by trip | every kind: last carrier pays fare and rating | yes | town-mood-step-a-stage-5.md |
| Rescue reward | below the stranding cost for every kind | yes, no printer | town-mood-step-a-stage-5.md |
| Weekend by place kind | town hall, post office, offices, school, university, HQ closed; libraries, stores open | yes | civic-buildings.md |
| Night by place kind | police, fire, city hospital 25% night jobs | yes | night-shifts.md |
| Summer by age | workers 1 in 2 on holiday, kids no school, students no class, retired unchanged | yes | weekends-and-summer.md |
| Summer by job kind | school and university staff still work | no (finding 4) | weekends-and-summer.md:60 |
| Sunday by trip | family visits doubled, others unchanged | yes | weekends-and-summer.md |
| Festival news | 2 peep days ahead, one news slot | yes (`peep_festival.cpp:24`) | festivals.md |
| Home empties by cause | renewal: leave the map (decided); company clearing, store, passage, promenade, hotel: containers | yes | moving-house.md:140 |
| Home empties by cause | boxed street cut: leave the map | no (finding 1) | moving-house.md:140 |
| Home empties by cause | shedding: move to a growing town in 45 minutes, else leave; containers expire after 30 days | yes | moving-house.md |
| Home empties by cause | corridor homes rehoused; set callback and long-empty homes hold nobody | yes | peeps-towns.md |
| Refill vs shed | shed under 50% needs or power, refill from 75% with food and power | yes, a gap on purpose | needs-loop-leaving-homes-and-shortage-news.md |
| Founding size | no shed below `peep_founding`, errands only above it | yes | town-needs-everyone-buys.md |
| Store kind by needs rule | grocery, goods, clinic, meal count in shares; fuel by founding and growth draw | yes | town-needs-meals-out.md |
| Store due by town size | village civic under 1,000; town and city looks above; university 10,000 | yes, but see finding 2 | universities.md |
| Character by effect | patience differs for all six; no other rule reads it | yes, decided for five, university see finding 2 | town-character.md |
| Walk range by trip | shop 20 tiles, work, school, leisure 10 | yes | longer-peep-day.md |
| Move reach | 45 minutes, only towns growing and allowed to grow | yes | moving-house.md |

Joins with the sibling audits: finding 1's lost workers fall in crews (`rules-freight`); stranding fares and the
rescue rating are paid by companies (`rules-company`), whose side I did not check beyond the sums.
