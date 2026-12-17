# Rules audit 2026-12-02: rules-freight

Theme: industries, crews and shifts, orders, linked production, the producer store, flow pace, on call, receiving
hours, shared stop delivery, freight reach, stores and shelves, the builders' yard, power, freight pay and units,
ports, airports, road stops, lights and motorways. Farm fields left out. Brief:
[2026-12-02-rules-brief.md](2026-12-02-rules-brief.md).

Counts: 7 findings. 1 severe, 6 small. By kind: 3 decision, 1 code, 3 record.

## Findings

### 1. A ship or plane waiting at a shut door holds the only berth or stand all night

- Sides: `design/receiving-hours.md:98` ("Ships and aircraft still wait at a shut door, as trucks do", default) and
  `receiving-hours.md:175` against `design/ports.md:243-253` (a dock takes one ship, the rest wait at anchor, an oil
  rig is one berth) and `ship_berth.cpp:43,1019-1022` (a moored ship yields only after `BERTH_YIELD_DAYS` 15 days).
  Code: `economy.cpp:1371-1374`, `VehicleDropsInYard` is true for trains only.
- In play: a coaster with milk reaches a quay by a dairy (two shifts, shuts at 22:00) at 22:30. It moors and waits
  until 06:00. The station's tanker line, loading oil at the same dock, lies at anchor for 7.5 hours reading
  "Waiting for a berth". The 15-day yield never fires for a wait under a day. A plane at a shut door holds its stand
  the same way and the next plane flies its holding loop. The same holds for a stayed-in ship with freight aboard
  (`design/freight-departures-on-call.md:47`, "stays in the stop when it has ... freight aboard"): it keeps the berth
  up to 15 days. Trucks hold a bay too, but the stock blocked backstop lets a queue pass after 1,480 ticks.
- Severity: severe. It stops a second line's flow at a shared dock overnight.
- Kind: decision. The ports work was built after receiving hours, and neither page weighs the berth.
  - A, yard drop for ships and planes as for trains. In play: ships and cargo planes set out freight at any hour,
    as real quays and air cargo sheds do round the clock. Berths and stands free at once. Cost: one line in
    `VehicleDropsInYard`, and the window string "trains at any hour" names the modes.
  - B, a ship at a shut door gives up its berth and waits at anchor, moors again at opening. In play: the door
    stays visible and nothing blocks. Cost: medium, a new anchor reason in `ship_berth.cpp`, planes unsolved.
  - C, keep as is. In play: one shut buyer by a one-dock port stops every other line there all night.
  - Pick: A. Ports and airports are the places that never close, and A is the smallest change.

### 2. The offshore platform takes deliveries 06:00 to 18:00, though its crew works day and night aboard

- Sides: `design/sea-industries.md:70` (crew aboard 14 days on 12-hour day and night shifts) and
  `design/receiving-hours.md:15` (a plant that runs round the clock takes deliveries round the clock) against
  `industryset/src/industries.pnml:194` (no hours badge) and `peep_crew.cpp:244-248` (`PeepIndustryHoursOf` falls to
  `Day`), so `peep_receiving.cpp:49` gives 06:00 to 18:00. `industry_gui.cpp:1302-1304` adds an at-sea wording of that
  line, so the hours show, but no page decides them.
- In play: a supply ship with food reaches a platform at 19:00 and waits on its one berth until 06:00, while the
  oil tanker loading there lies at anchor all night (finding 1). The industry window reads "Takes deliveries 06:00
  to 18:00" for a site whose crew eats at midnight and drills round the clock.
- Severity: small. The platform holds 14 days of food, so nobody goes hungry.
- Kind: code, region `work` (`peep_receiving.cpp`). Fix in `PeepReceivingClass`: platform types take any hour.
  Do not give the platform the `peeps/round_the_clock` badge, since `FitCrewRoster` would then roster a crew that
  already runs its own 28-day rota (`PeepPlatform`). Finding 1's pick A also covers it for ships.

### 3. A power station short of crew costs nothing

- Sides: `design/job-scale.md:103` (a power station has 60 jobs) and `design/industry-shifts.md:28` (rostered on three
  shifts) against `design/town-needs-power-and-reach.md:28` ("The crew does not cap the burn", 2026-10-11, written
  before crews had rosters) and `peep_power.cpp:185-217`. `UpdatePeepPower` reads stock and credit, never
  turnout or `crew.output`. Every other industry kind pays for a short crew: producers make less, factories work
  stock slower (`peep_crew.cpp:951`), platforms and fish farms drop to contractors at a quarter.
- In play: a power station whose 22:00 shift has no night bus and whose day shifts lack an early one reads "too few
  workers in reach" in its Workers row, yet its towns read "Power: 100%". A player learns the row means nothing.
  The company power credit there (`peep_power.cpp:680`, rules-company) is not capped by crew either.
- Severity: small.
- Kind: decision.
  - A, the burn follows turnout as output does: a station hands out at most 25% plus 75% of turnout of its towns'
    want. In play: a power station needs its crew carried in, as a mine does, and a short crew shows as towns
    waiting for power. Cost: small, one factor in `UpdatePeepPower`, and the town window's cause line names it.
  - B, keep it, and record that power stations are exempt because power follows coal alone. In play: 60 jobs per
    station are only a number.
  - Pick: A.

### 4. A plant's night shift always gets in, by a car nobody sees

- Sides: `design/industry-shifts.md:39` ("its employer drives it when no service runs, so a plant with no night
  service costs fares, not output", default) against `design/company-jobs.md:174` (company staff get the employer
  drive "which the vans make real"). Code: `peep_trip.cpp:2393-2408`, `CoveredByEmployer` returns true for a night
  shift and `EmployerDrive` wakes the peep at work after a timed drive, with no vehicle and no cost.
- In play: a steel mill with no night service fills its 22:00 shift every day, so a third of every round-the-clock
  plant's duties never depend on the player's network. Only the 06:00 and 14:00 shifts can be short. At a company
  site the same drive runs as a visible van with a driver.
- Severity: small.
- Kind: decision.
  - A, a plant's night duty with no service is skipped as a day duty is (`SkipPlantDuty`). In play: a round-the-clock
    plant needs a night bus, and its window names the unfilled shift. Cost: small, drop the night case from
    `CoveredByEmployer` for industry tiles. The 2026-11-17 test counted 808 skips with night service removed.
  - B, keep the invisible drive and record why plants differ from company sites. In play: unchanged.
  - Pick: A, since every other shift at a plant already works this way.

### 5. Stale: stores take "their own week" first

- Sides: `docs/peeps-industry.md:197` ("Stores take their own week first") against `peep_internal.h:102`
  (`STORE_WAREHOUSE_DAYS = 2`), `economy.cpp:1281-1300` and `design/town-needs-delivery-room-and-stocks.md:169`
  (2 peep days).
- In play: nothing. A reader sizing a store delivery from the code page gets 3.5 times the real first share.
- Severity: small. Kind: record. Fix the line to "their own 2 peep days".

### 6. Stale: the producer store keeps only today and yesterday

- Sides: `design/producer-store.md:94` ("keeps today's and yesterday's output, so a farm with no stop holds 1 to 2
  peep days") against `design/linked-production.md:28` ("no longer throws the older day away") and
  `docs/peeps-industry.md:233` (fills to `PeepStoreCap`, never trimmed).
- In play: nothing. A reader expects a farm found late to hold 1 to 2 days when it holds 2, then stands idle.
- Severity: small. Kind: record. Add to line 94 that linked production (2026-11-17) keeps the store whole up to 2
  days of the crew's pace and then idles the producer.

### 7. Stale: power reaches 96 tiles and burns only for growth

- Sides: `design/town-needs-power-and-reach.md:14,19` (towns within 96 tiles, coal only for residents past the founding
  size) against `design/town-power-coverage.md:31` (128 tiles, else the nearest station) with `peep_power.cpp:44`
  (`POWER_REACH_TILES = 128`), and `docs/peeps-industry.md:157` (every resident burns, founding share second).
- In play: nothing. The page's index line reads as the power rule, and both figures are old.
- Severity: small. Kind: record. Add a line at the top of the page pointing to town-power-coverage.md for reach and
  town-needs-everyone-buys.md for who burns.

## Checked and fine, worth naming

- Hours badges in `industries.pnml:195-208` match `design/industry-shifts.md:28-30` type by type.
- Delivery split, need and the switch (`economy.cpp:1293-1330`) follow `design/industry-orders.md` step 1, with
  shut takers skipped in both passes and passengers and mail never kept for a door.
- Units: the platform's drilling (`peep_crew.cpp:528-535`), its food (`EatPeepPlatformFood`) and the power room
  turn tonnes into units through the cargo's weight, so tenths cargos come out right. Ship holds count mass.
- Clocks: `freight-flow-pace.md` and `producer-store.md` figures (10.8 and 7.8 peep hours at day length 76) match
  `PEEP_TICKS_PER_HOUR` 1,800. Every vehicle set ages cargo at 5,180 ticks a period, so a 12-hour door wait costs
  about 4 periods of pay.
- Hourly industry pass strides by 1,800, so industries past index 1,800 still run (`industry_cmd.cpp:1400`).
- Coast refineries, oil wells and sand pits are founded with a water side (`industry_regions.cpp:63-65`), as the
  freight reach page picked for docks.
- Constants match pages: `WAREHOUSE_DAYS` 8, `TAKER_LOW_DAYS` 2, `PLATFORM_STORE_DAYS` 14, `YARD_WAREHOUSE_DAYS` 7,
  power credit room 500 MWh = 200 t at 2.5 kWh a kg.

## Sibling checks

| Rule | Mode or kind | Has it | Page |
|---|---|---|---|
| Receiving hours | land plants by class | yes | receiving-hours.md, industry-shifts.md |
| Receiving hours | stores, builders' yard | yes, day 06:00-18:00 | receiving-hours.md |
| Receiving hours | power station | yes, any hour | industry-shifts.md |
| Receiving hours | offshore platform | day hours, unrecorded | finding 2 |
| Receiving hours | fish farm | yes, day | sea-industries.md |
| Receiving hours | houses, transfers, tanks, power credit | decided-no | receiving-hours.md, peeps-fuel.md |
| At a shut door | train | yard drop | receiving-hours.md |
| At a shut door | truck in a bay, lay-by or yard | waits, decided (someone signs) | receiving-hours.md:114-122 |
| At a shut door | ship, plane | waits and holds berth or stand | finding 1 |
| Refused freight | every taker kind | stays aboard, unpaid, never lost | peeps-industry.md Freight share |
| Refused freight | passengers, mail | always off where accepted | economy.cpp:1277 |
| Short crew costs | producers, factories | yes, output and stock work | job-scale.md Round 6 |
| Short crew costs | boat grounds, platform, fish farm | yes, ships or contractors at a quarter | peeps-industry.md |
| Short crew costs | power station | no | finding 3 |
| Short crew costs | stores, builders' yard | not checked, rules-people | |
| Staff get there | day shifts at plants | own ride or skip | industry-shifts.md |
| Staff get there | night shifts at plants | invisible employer car | finding 4 |
| Staff get there | platform, fish farm, boat grounds | crew boat, workboat, ships | sea-staff-boats.md |
| Producer store | every producer, sea grounds included | yes, 2 days | linked-production.md |
| Linked production | producers and plants | yes, production callbacks exempt | linked-production.md |
| On call | freight lines, every mode | yes, passengers and mail off | freight-departures-on-call.md |
| Full load holds | on-call line | transfer feeders only, decided | freight-departures-on-call.md |
| Freight reach 1 tile | road, rail, dock, airport terminal | yes, mail keeps the square | freight-stop-reach.md |
| Units by weight | platform food and fuel, power, ship draft | yes | peeps-code.md Units |
| Errors for refusals | lights, short stops, motorway drags | yes, error texts named | roads-traffic-light-lines.md, motorways.md |
| Draft load cap | ships | yes, details window text | water-depth-code.md |
