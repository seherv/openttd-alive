# Where a need goes: blueprint

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Option B of [demand-rule-blueprint.md](demand-rule-blueprint.md) Open "Where a need goes", picked by the user on
2026-12-10 ("definitely B, the proper solution"). Before it, three places sent a need without reading supply: a town's
power want counted in full at its nearest station, a taker on several networks split its need evenly over them, and
tanks and credits filled to their full size before anyone else. The key pass also split a supplier's key over plants
only. The rule: a need goes where supply can reach it.

Critic round 1 changed two details of B as first offered (answers at the end): a town's want splits by coal supply
alone, not by what each station burned that day, and tanks and credits join the by-need split instead of filling to
their target before it. After round 2 the user picked how a town near two fed stations splits its want (2026-12-10,
"1"): by the coal each station's mines can send, so every line with coal gets used.

## Cases

S rows run on made-up surveys and power passes (`peeps_demand test S<n>`). Rows marked "reach kit" build real stops,
joined into networks by `IncreaseStats`, in `peeps_reach test`. The real stop walk and power pass are also checked by
the invariants in `peeps_check` on the standing save.

| Row | Setup | Expected |
|-----|-------|----------|
| S16 | Reach kit: a company's credit at a power station, a coal mine's stop on its network | the credit listed once as a credit, apart from the station's coal input, the mine among its suppliers |
| S17 | Town needing 8 t in reach of a starved station (no coal line, nearer) and a fed one (a 10 t pool) | fed one wanted 8 t, starved one 0 |
| S18 | Town needing 6 t, nearest station has no coal line, the second has a 10 t pool and holds none | the second is wanted 6 t, so its room opens |
| S19 | Reach kit: grocery with a bay in N1 near a greenhouse's stop and a bay in N2 with no supplier | listed once with both stops, the greenhouse among its suppliers and asked its whole need |
| S21 | Steel mill of key 10 serves a goods factory and a builders' yard needing 2 | the yard's 2 first, the factory's supply in 8 |
| S22 | Store needing 3, suppliers of key 2 and 1 that also serve plants | the store takes 2 and 1, the plants split the rest |
| S23 | Town needing 15 t, S1 nearer with a 10 t pool, S2 with its own 10 t pool | each wanted 7.5 t and burns it |
| S24 | Town needing 5 t, no station in reach has a coal line | the 5 t at the nearest station in reach |
| S25 | Supplier on both networks of a two-network taker | one buyer, the taker's need counted once |
| S26 | S23's town, S1 holds 0 today, S2 holds 60 t | wants stay 7.5 t each, the town burns 15 t at S2 |
| S27 | One mine of key 10 serves two power stations and a credit needing 2 | one pool of 8, both stations draw on it |
| S28 | Two towns needing 8 t each, one 10 t pool at S1, the second town also near S2 with its own 10 t pool | the town with one station wanted 8 t at S1, the other 1.334 t at S1 and 6.666 t at S2 |
| S29 | Town needing 10 t, its station wanted 10 t holds 100 t at half crew | it burns 5 t there, not more on the second sweep |
| S30 | Town needing 9.8 t, S1 and S2 with their own 10 t pools, then S1's at 9.5 t | 4.9 t at each, then 4.775 t and 5.025 t, both wanted |
| S31 | One 20 t pool feeds P1 and P2, P4 has its own 10 t. A needs 4 t at P1, B 14 t at P2 and P4, C 10 t at P4 | A 4 t at P1, C 10 t at P4, B 14 t at P2 and none at P4 |
| S32 | T wanted 10 t at its empty S1 and borrows at S2 (15 t, no line), U's founding residents want 10 t at S2 | U gets its 10 t, T the 5 t left |
| S33 | Fill order of tanks at 10%, 50%, 30% of their lines, one with no line, one with a line under a litre | 10%, 30%, 50%, then the two with no line in their own order |
| C28 | Petrol station with its own room, a road depot tank of 50,000 L using 2,000 L a day, empty, its room plus 30,000 L arrive | station its own room, tank 28,000 L to its target, then 2,000 L of top-up |
| C29 | Credit drawing 2 MWh a peep day, empty | need = the draw plus the refill to its target over coal's days, in coal units |
| C30 | Credit draw of 20 MWh on one day in ten | the average moves a quarter a day, as a tank's use (C20b) |
| C31 | Rail depot tank of 150,000 L using 10,000 L a day, petrol station selling 3,000 L a day, 15,000 L a day for 14 days, from empty | each day the station gets its own room first, the tank the rest, nothing left over |
| C32 | A charge asks 6 MWh in reach of three credits, two of them fillable by a company stop, all empty | each fillable credit records 3 MWh of draw, the third none, though nothing was taken |
| C33 | Rail tank at 21,000 L using 2,000 L a day, road tank at 10,500 L using 3,000 L a day, 19,200 L arrive | the busy road tank, lowest against its target, takes it all |

Left out:
- A town with no station in reach draws from its nearest only, as today. Reach is 128 tiles and map generation builds
  a station for every town it can, so a second station out of reach with its own line is left for play to show.
- A short crew does not lower a station's share. Coal piles up at a station whose crew burns less than it gets, its
  intake closes when full, and the town is short, as with any short crew (DESIGN.md Jobs must cost when short).
- Today's burn does not move the split, so wants hold still day to day. A station the town drains faster than its
  line feeds it lends from its neighbours through the second sweep (S26).

## Parts

- Survey listing (`peep_linked.cpp`, `ListTakers`): a taker is an industry input, a fuel tank (by tile) or a credit
  (by power station, its coal input and company). Its key is (type, industry, input, tile, company), so a credit never
  merges with its station's input. Each is listed once in `survey.takers` with all its stops as (network, stop) and
  its whole need. The survey keeps only which networks have houses taking the cargo.
- Supplier set (`LinkTakers`): a supplier serves a taker when they share a network on which `CanServe` holds for
  their stops there. The split groups takers by this set, as before. A credit's stops are the company's stations whose
  coal fills it, from `StationCredits`, so the listing and the fill read one rule. A credit and its station's coal
  input count as one buyer on the supplier's input line.
- Key pass (`RunKeyPass`): each round, a taker that is no plant input (store, power station, platform, tank, credit)
  takes its need first from its suppliers, split by their last round keys. The rest of each key splits over the plant
  inputs it serves by capacity, as before. A supplier whose first shares pass its key gives the plants nothing.
- Coal pools (`peep_linked.cpp`, `PeepCoalPoolsOf`): the hourly pass makes one pool for each coal supplier that
  serves a power station, its whole key less what the supplier's takers other than plants and power stations (credits
  above all) take first. Each power station lists its pools, so a mine serving two stations is one pool both draw on
  (S27). Whole keys, not need shares, so a station wanted nothing yet still sees the line built to it. A peep midnight
  runs the hourly pass in the same tick before the power pass, which reads them. Another tick (a console run)
  surveys again.
- Power pass (`peep_power_pass.h`, plain structs and two pure functions, so the S rows run them on made-up stations):
  - `SplitPowerWant`: towns with fewer stations in reach go first, ties nearest first, so a town with a choice does
    not take the only coal of a town without one (S31). Each town splits its need over its stations by the coal still
    in their pools, and draws that much out. What the pools cannot cover, a rounding rest or a shortfall, goes to its
    nearest, coal or not, so that station asks for the coal a new line would bring (default, review 2026-12-10). The
    growth part splits first, then the founding part. Stock and today's burn are no input.
  - `HandOutPower`: two sweeps nearest first, each running the growth part, then the founding part with its keep.
    The first asks each station for the town's want left there, the second for the town's need left anywhere, so
    every station serves the towns that wanted it, founding residents too, before any town borrows (S32). A station
    gives a town at most its crew share of what the town asked of it, the asks counted at most to the part's need.
  - `UpdatePeepPower` fills the structs from the world and writes each station's towns with burned and wanted. A town
    at its founding size reads its share of power from what its founding residents got at this pass, so its growth
    follows the coal it was really handed.
- Credits (`peep_power.cpp`, `peep_fuel.cpp`): each credit holds its watt hours, a draw average and today's draw. A
  charge takes from the nearest credits first and records each take there. What no credit held spreads evenly over
  the grid's credits a company stop can fill, or over all when none can (`SpreadPowerDraw`, pure), so an empty credit
  still asks for coal. The peep day roll moves the average a quarter of the way, as a tank's use.
  Target = min(draw × coal's days, the credit room), need = max(0, draw + (target − held) / days), from
  `PeepRefillTarget` and `PeepRefillNeed`, which tanks use too.
- Tanks (`peep_fuel.cpp`): target = min(use × fuel's days, size), the same function for the need and the fill.
- Stop order (`economy.cpp`, `SplitAtStop`): stores take their own room first, then industries and the company's
  tanks or credits at the stop, as one taker with room up to their target, split by need, then evenly by room. Then
  tanks and credits top up to full, then houses take the rest. A fill goes lowest against its line first, the target
  or the size. The room a vehicle waits on still counts tanks and credits to full.
- Save (`sl/peep_sl.cpp`): each credit's draw average and today's draw, `XSLFI_PEEPS` 4. An older save starts them
  at 0, so a credit asks nothing until its first draws.
- Tests: the scene builder lists takers with several (network, stop) pairs and adds credits. The reach kit builds
  the stop rows (C28, C31, C33) on a real store and depots. S16 and S19 need coal and grocery networks the reach kit
  cannot yet join, so they skip, and `PeepLinkedBreaks` in `peeps_check` covers the listing on the standing save.

## Joins

| Join | Owner | Why both sides agree |
|------|-------|----------------------|
| Listing to split | survey | one entry per taker, its supplier set unioned over its networks, never a share of its need |
| Key to takers | key pass | one loop hands each key out, takers that are no plant input first, so no supply counts twice |
| Coal pools to power want | hourly pass | the power pass reads the pools the hourly pass set in the same tick |
| Power want to station need | power pass | `wanted` is written only by `UpdatePeepPower`, `PeepPowerWanted` sums it |
| Want to burn | power pass | `HandOutPower` asks each station for its want first, then for what towns still lack |
| Credit listing to credit fill | `StationCredits` | the survey and the fill call it |
| Tank and credit target to need and fill | `PeepRefillTarget` | the need, the room to target and the fill line all read it |
| Charge to draw average | credit | `ChargePower` writes today's draw where it took, the rest through `SpreadPowerDraw`, the day roll moves the average |
| Stop order | `SplitAtStop` | one split hands the units out, each pass taking only what the one before left |

## Data

- Taker kinds: industry input, tank, credit (3). Values: type, industry, input, tile, company (5).
- A town at a station: wanted and burned, wanted only (no stock), burned only (the second sweep), neither (4). Values:
  want there, burned there (2).
- A station's want reads 3 values: its pools (from the hourly pass), what towns earlier in the order drew from them,
  and its pairs (sorted by distance). A credit's draw is in its pools already, through the credit's need in the key
  pass.
- A tank or credit at a delivery: below target, between target and full, full (3). Values: held, target, size (3).
- `PeepPowerCredit`: watt hours 8 bytes, draw average 8, today's draw 8.

## Invariants

- Each taker is listed once: `PeepLinkedBreaks` in `peeps_check`.
- A town's wants over its stations sum to its need: `PeepPowerOff`, S23, S28, S30.
- A town's burn sums to what it got, at most its need: `PeepPowerOff`.
- A taker that is no plant input takes at most its need from the key pass: by `SplitOf`, and S21, S22.
- The power wants follow coal supply only, never stock or burn: S23, S26, S27, S28, S30, S31 run the pure functions.
- Credit draw averages feed the state digest and the save: `regress.sh` sync.
- The power pass stays within the bench: `power_max_us` against the merge base, beside `regress.sh` bench.

## Skeleton

One step builds every part: the listing, the key pass, the coal pools, the power want and handout, credits as takers
with their draw average and save, tank targets and the stop order. `peeps_demand test` and `peeps_reach test` run
every row, and the invariants join `peeps_check`. Then `regress.sh` at 20 months.

## Critic answers (2026-12-10, round 1)

- 1, a want that followed today's stock shut a station out: the want splits the whole need by reach alone, and the
  handout asks for the want first (S26).
- 2, which credit records a draw: what the charge asked, spread over the credits a company stop can fill (C32).
- 3, a credit merging with its station's input: the taker key holds the type.
- 4, tanks to target first still starved a port's store: tanks and credits join the by-need split, after stores'
  own room (C31).
- 5, reach overstated: each key splits over the stations it serves, credits' draws come off, the reach is used up
  nearest first (S27, S28). A short crew stays out, under Left out.
- 6, the listing had no real test: S16 and S19 run in the reach kit on real stops. A check that rebuilds the stops
  from the same sources only repeats the listing.
- 7, a second survey on the busiest tick: the power pass reads the reach the hourly pass set in that tick.
- 8, fills sorted by size: a fill goes lowest against its line first (C33).

## Critic answers (2026-12-10, round 2)

- 1, reach used nearest first left a second line idle and flipped its intake day to day: the user's call, a town's
  want splits over its stations by the coal their pools still hold. A want of 0 now means no coal line (S23, S30).
- 2, a credit's draw came off a station's reach though the credit took none of its coal: nothing comes off a
  station. A credit's need goes through the key pass, so only a credit its station's suppliers serve takes from the
  pools (S27). A charge records its draw where it took, and spreads only what no credit held (C32).
- 3, the handout gave growth past the crew, and a borrower took a founding want's coal: the asks count at most to the
  part's own need, and both parts' first sweeps run before either second sweep (S29, S32).
- 4, keys split evenly understated a shared network: a key is one pool its stations draw from, and towns with fewer
  stations draw first (S27, S31).
- 5, two readers of the old handout: `PeepPowerOff` no longer counts a burn past the want as off, and the founding
  share reads what the founding residents got at the pass, not a crew chain of its own.
- 6, the key pass gives plants a smaller share than the stop does: accepted. The key pass only sets how fast plants
  make goods, and the stop's split by need decides where each delivery goes.
- 7, test gaps: C29 has its numbers, C31 checks each day's split and notes the holdings. A credit beside its
  station's input at a real stop, and pools on real stops, wait with S16 for coal networks in the reach kit.
