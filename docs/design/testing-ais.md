# Testing AIs

Our own AI companies for the test saves, in place of the stock AIs. Raised by the user on 2026-11-16 in the airport
discuss and handed to the session New AIs. Agreed on 2026-11-16 in round 1 (Agreed below), built (Built below).

## The ask (user, 2026-11-16)

- "the game has changed so much that stock ais don't even belong here anymore", "we will make our own ais in the
  future".
- The plan: basic testing AIs that fit our game first, then the stock AIs go, tests included.
- Rules that stand: AIs are traffic and extra players in tests, never a pass or fail check, never a run of their own,
  and no profiling of AI code paths (2026-10-23, 2026-11-11).

## What the stock AIs do today

- Traffic on the standing save `tools/testbase/ai4sets.sav`: buses, trucks and trains that peeps board and freight
  rides, so peeps, crews and freight run under load in `regress.sh`, `sync_test.sh` and `play_test.sh`.
- Extra players in the sync test. Their building and buying are the only company commands mid-test besides
  `SYNC_STEPS`.
- `tools/townsets/run.sh` and `run_grow.sh` start the same 4 AIs for growth runs.
- The scene AIs (MoneyTest, LayByTest, TurnTest, LightTest, WalkShow, the set shows) are ours already and stay.

## What goes wrong with them

- `make_ai4sets.sh` loads none of our vehicle sets, so the standing traffic is base vehicles, which play no longer
  sells. With our train set loaded, ChooChoo finds no wagon.
- No AI builds a food line, so food tests need `peeps_feed`. No AI runs a line, a timetable mode or Replace fleet.
- The save needs tricks to get built: a 5M loan ceiling, 2 years at day length 20 so the AIs plan from real
  passenger counts, `CargoLines=0` and `fullLoad=2`. trAIns goes bankrupt, and RoadRunner's script dies at the first
  industry closure after a load.
- Every company on the save is an AI, so `SYNC_JOIN` needs another save.
- The save starts in 1950, real games in 2020.

## Attack

- Two jobs share one word. Building a busy network is most of the value. Acting as a live player matters to the sync
  test alone, and the useful live commands are our own (lines, timetables, Replace fleet), which no stock AI calls.
- Lines need a script API. `src/script/api/` has no class for anything of ours. Without one the AI runs plain shared
  orders and the standing tests never touch departures, timetable modes or Fleet spacing. `ScriptLine` would wrap the
  9 commands in `peep_line_cmd.h` plus getters: one class pair, registered in the API's CMakeLists, kept in step as
  line commands change. The real AIs later need it too.
- Plan by rule, not by profit. An AI that weighs routes by money breaks whenever prices move. A fixed plan read from
  the map (the biggest towns, the chains that feed the stores) builds the same network from the same seed, so a
  rebuilt save is the same save.
- Money. With `difficulty.infinite_money` on in test saves no AI goes bankrupt over a price change, and companies
  still pay and earn, so the money code still runs.
- Edge breaks over a 16-month run: a town removes a stop, an industry closes, a model goes off sale. Upkeep covers
  each, or the network thins as the test runs.

## Directions

### A. One live AI with roles (my pick)

- `PeepsAI`, one Squirrel script in `tools/ai/`, run by 3 companies with a role each:
  - city: buses and trams on lines inside the biggest towns,
  - link: trains and coaches between big towns,
  - freight: food, goods and medicine into our stores, coal into power stations.
- In its first months it builds a fixed plan from the map, every vehicle on a line, with our vehicle sets.
- Then light upkeep once a month: a vehicle added to a line that runs full while none of its vehicles stands in a
  depot, Replace fleet when a model ages, a stop rebuilt where a town removed it. These are the live commands the sync
  test sees.
- Cost: `ScriptLine` in jgrpp, the script, and a new standing save. The script sleeps between upkeep rounds, so a test
  month costs little.

### B. A builder that stops

- The same plan and roles, but the script ends once the network stands, and tests load the save with no AI running.
- Fastest tests, and nothing changes after the build.
- Loses the live company commands in the sync test, and the network never follows growth or closures.

### C. Scenes only

- No map-wide AI. Each feature test builds its own small scene with a scene AI, as MoneyTest and LayByTest do, and
  the standing save keeps towns and peeps only.
- Cheapest to keep, but the standing tests lose the busy shared map where desyncs and slow paths between systems show.

## Comes with any direction

- The new standing save starts in 2020 (standing saves move at their next rebuild), loads all our sets, and keeps one
  human company so `SYNC_JOIN` works on it.
- `ai4.sav` (vanilla economy) goes with the stock AIs, since no design keeps the vanilla economy.
- When the new save is in, the AGENTS.md sentence on tests and the stock AI quirks in docs/tools.md change with it.

## Agreed (user, 2026-11-16)

- Round 1 asked: A, B or C, `ScriptLine` now or later, infinite money, the three roles now. Answer: A, now, yes, yes.
- Ships come later. Planes, and testing them with PeepsAI, wait until the whole modular airports build is finished
  (user, 2026-11-16, "which is a lot"), plus a script API for its pieces. The 7 steps are in
  [modular-airports-build.md](modular-airports-build.md).

## Plan defaults (mine, open to change by playing the tests)

- The script reads its role from an AI setting (`start_ai PeepsAI role=<n>`). Save and Load keep the role and how far
  the plan got, and a loaded game picks its lines and vehicles back up from the map, never building the plan twice.
- city: in each of the biggest towns a bus loop of 4 to 6 drive-through stops spread over the town, a depot among the
  homes so it gets staff, and a tram line in the 2 biggest. One company HQ in its first town.
- link: coaches between town pairs 40 to 120 tiles apart over the roads, the road pathfinder building the gaps, and
  rail between 2 or 3 pairs of the biggest towns. One train per rail link, since a single track holds one; coaches
  carry the spaced intercity load.
- freight: chains that end in our stores and power stations, trucks with a full load at the producer.
- Every vehicle runs on a line. Most keep the new line's Fleet mode, a few lines run Headway with a window, so the
  standing tests cover both.
- Upkeep once a month: a vehicle added to a line whose stops pile riders or cargo (capped per line and per company),
  Replace fleet for an aged or retired model, a removed stop rebuilt or its line dropped. Nothing judges profit.
- Vehicles come from our sets only, picked by capacity and speed for the job.
- The new save aims at the tracked save's traffic or more: 14,757 peeps boarded a month and 1,720 riding at a time in
  its second month at day length 76. That is a target for the save, not a test check.

## Build order

1. `ScriptLine` and `ScriptLineList` in jgrpp, in the worktree `jgrpp-ais` on branch `ais`.
2. `PeepsAI` in `tools/ai/PeepsAI/` with the city role, checked on a 512 map.
3. The link and freight roles.
4. `tools/testbase/make_standing.sh` builds `standing.sav`: 1024, 2020, all our sets, infinite money, day length 76,
   the human company 1 and 3 PeepsAI companies, `peeps_founding all 99` before the save. It replaces `ai4sets.sav`.
5. Tests and growth runs move to the new save and `PeepsAI`, `make_ai4sets.sh`, `ai4sets.sav` and `ai4.sav` go, and
   AGENTS.md and docs/tools.md follow.

## Built

1. `ScriptLine` and `ScriptLineList`: jgrpp 1b278bc520 on branch `ais`, plus 4aaa83de70 for `peeps_line retire`.
2. The city role and `tools/ai/run.sh`: f022ad9.
3. The link and freight roles: b35b2b5. With step 4 a rail link joins pairs among the 32 biggest towns, since 16 found
   none on most 1024 seeds.
4. `make_standing.sh` builds `standing.sav` from seed 3 in under 2 minutes: 6 months, the city role over 24 towns
   (24 lines, 59 vehicles), the link role (8 lines, 3 of them rail, 18 vehicles) and the freight role (10 truck lines,
   20 vehicles): eggs, the clothes chain from wool, coal, and the medicine chain from oil wells through the refinery and
   the pharma lab to a clinic. Its last month boarded 50,407 peeps, 3.4 times the old save. Months 2 to 6 held 730 to
   1,015 riding at a time, under the old 1,720. Seed 12 has no medicine chain to run: its one pharma lab with chemicals
   in reach lies 192 tiles from the nearest clinic.
5. Tests and the town set runs moved to `standing.sav` and PeepsAI. A run whose save's AI does not load as saved fails,
   so no stock AI runs in its place.
6. Teardowns (`teardown.nut`): a dropped line, a line gone and a plan that fails partway each queue what they built.
   Each wake sends the vehicles to a depot and sells them stopped there. A vehicle still out after 20,000 ticks gets a
   spare depot beside it, 3 times at most, then stays a stray. Then the stations no line calls at, the depots and the
   train or tram track no live line holds come up. Road stays, and so does the road under a drive-through stop. The
   queue is saved, so a load mid-teardown finishes it.

## Catching up with the game (user, 2026-11-19)

- "looks like we'd have to improve the ai anyway, because we've added SO much stuff to the game", said while keeping
  the fare. No direction picked yet.
- What the standing save shows in 2021 ([town-needs-money.md](town-needs-money.md) Everyone buys measured and
  Passenger pay by vehicle):
  - The freight role's 10 truck lines each link one producer with 2 trucks that run nearly empty. All but one truck
    lost money, while the map's mines and farms could fill far more.
  - The link role's ICE 3 trains lost £87,416 each at the median.
  - The city role's buses and trams took £2.82 million in fares, so nearly all the save's income is passengers.
