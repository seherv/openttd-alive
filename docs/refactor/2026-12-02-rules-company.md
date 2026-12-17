# Rules audit 2026-12-02: rules-company

Read-only audit of the rules a transport company plays by, per [2026-12-02-rules-brief.md](2026-12-02-rules-brief.md).
6 findings: 2 severe (1 code, 1 decision), 4 small (1 decision, 3 record). Sibling checks are in the table at the end.

## 1. The sets take fuel off running cost at stock pace, so running plus fuel overshoots

- Places: [../peeps-fuel.md](../peeps-fuel.md):139 says `set_running` takes a year's fuel off the figures' running cost
  "so running plus fuel stays near the real figure". `tools/vehiclesets/figures.py`:897 counts that year's km as
  `YEAR_TICKS / round_trip(...)`, and `round_trip` (figures.py:38) times travel with the `TripModel`s of
  figures.py:50-57, timed at stock pace. Vehicles now drive at 60% of stock ticks on road, 78% by train and 52% by ship
  ([../design/longer-peep-day.md](../design/longer-peep-day.md):121), and `ChargePeepFuel` charges by distance.
- In play: a bus covers about 1/0.6 = 1.67 times the km a running tick that `fuel_year` assumed, a ferry about 1.9
  times. Its running cost was cut by the fuel of the slow km and it then burns fuel for the fast km. The record shows
  it: the city company in 2021 ran at £410,000 and burned £664,000 of fuel
  ([../design/town-needs-money.md](../design/town-needs-money.md):135), fuel at 1.6 times running where the sets
  meant fuel to be a share of it.
- Severity: severe (money, every road, tram and ship model).
- Kind: `code`, region `tools` (figures.py). Scale `travel` in `TripModel.round_trip` by the mode's pace (road and tram
  0.6, ship 0.52; rail takes its share by hours at figures.py:917-920 and wants the same look; air stays). Rerun the
  vehicle set generators and `tools/play_sets.sh`. The `MOST_FUEL_SHARE` assert (figures.py:925) may then trip for
  thirsty models, which then show a burn or price out of line, as it is meant to.

## 2. The fare cut for faster vehicles is one factor for every mode, though the modes sped up differently

- Places: [../design/longer-peep-day.md](../design/longer-peep-day.md):162 cuts the passenger fare from £5.45 to £4.17
  (`industryset/src/cargos.pnml`:17, `price_factor: 27.82`) by the bus's measured 1.31 gain a tick. The same page's
  :108 and :121 leave planes at stock pace and speed ships to 52%. The check behind the kept fare
  ([../design/town-needs-money.md](../design/town-needs-money.md):132-147) measured buses, trams, coaches and trains,
  no plane and no ship.
- In play: a plane carries as many passengers a tick as before and is paid 1/1.31 = 0.76 of it, with running cost a
  tick unchanged, so an airline earns about a quarter less than the sets priced it for. A ferry gains about 1.9 on
  travel against the 1.31 cut and earns up to about 1.45 times its design. Trains (1.28) land near the target.
- Severity: severe (money for two modes).
- Kind: `decision`.
  - a. Keep one fare. Planes stay the weak mode and ships the strong one. No cost.
  - b. Correct by mode: give planes back their 1.31 and take ships' extra off, through the sets' per-model running
    cost or a fare factor a mode (the payment code already knows the vehicle type). Planes and ferries then pay back
    on the same rule as a bus. Cost: one generator change or a small payment hook, then a money run on a save with
    planes.
  - c. Speed planes up to 76% like the rest. Fixes the money, against the user's "they'd look like a blur" (:108).
  - Pick: b, folded into the open plane stats checkpoint in TODO.md.

## 3. A lobbied council rule never ends and keeps paying, so its price pays back for good

- Places: [../design/council-rivalry.md](../design/council-rivalry.md):45 prices a lobby at 6 months of the rule's
  allotment. [../design/council-rules.md](../design/council-rules.md):46 says a rule never ends, and :121 keeps a
  lobbied barriers rule in a town with no crossing every month, paid by stops.
- In play: a company lobbies barriers in a town without a level crossing. It has nothing to keep, so it pays the 6
  months once and earns the allotment (10% of the council budget) every month after, with no work and no way for a
  rival to take it, since rules are never tendered.
- Severity: small (bounded by the town's budget, but a steady income for nothing).
- Kind: `decision`.
  - a. Keep it. Lobbying is a long-term investment. No cost.
  - b. A lobbied rule ends after 24 months unless relobbied. Keeps lobbying a bet, not a pension. Cost: an end date
    in the rule's save record and a news line.
  - c. A lobbied rule with nothing to keep (no crossing, no truck traffic) pays nothing. Keeps the rule and stops the
    free income. Cost: one check a month a rule.
  - Pick: c, since it matches "pays for what it keeps" in the rest of the council.

## 4. council-rivalry.md still says the trucks rule is the only rule

- Places: [../design/council-rivalry.md](../design/council-rivalry.md):49 "Today the only rule is trucks off the old
  centre". [../peeps-council.md](../peeps-council.md):71-72: `IsCouncilRule` lists all five, each open to lobbying.
- In play: none; a reader plans lobbying for one rule when there are five.
- Severity: small.
- Kind: `record`. Fix council-rivalry.md:49 to name the five rules or point at council-rules.md.

## 5. council-first-wishes.md says nothing excludes company vans from the trucks count

- Places: [../design/council-first-wishes.md](../design/council-first-wishes.md):201-202 "Company vans are not on
  `peeps` yet, so nothing excludes them". `jgrpp/src/peeps/peep_council.cpp`:1961 returns for a company van in the bus
  branch, and `IsCouncilTruck` (peep_council.cpp:1914) never counts a bus or tram.
- In play: none; the code is right.
- Severity: small.
- Kind: `record`. Replace lines 201-202 with "Company vans are skipped (`IsCompanyVan`)".

## 6. company-jobs.md says a short HQ changes nothing, but an empty one makes no mail

- Places: [../design/company-jobs.md](../design/company-jobs.md):71-72 "Short changes nothing". The same page's :201,
  [../peeps-company-jobs.md](../peeps-company-jobs.md):165 and `jgrpp/src/object_cmd.cpp`:1150
  (`if (!PeepHqStaffed(tile)) return;`, true only while `workers > 0`) stop all HQ mail while nobody works there.
- In play: an HQ in a town no one can reach makes no mail. Partly short makes full mail, so "short" is right and
  "empty" is missing.
- Severity: small.
- Kind: `record`. Fix company-jobs.md:71-72 to "Short changes nothing, empty makes no mail, as a house with no
  residents."

## Sibling checks

| Rule by mode or kind | Result | Page or code |
|---|---|---|
| Crew wait: road, tram, train, ship, aircraft (both airport kinds) | yes | roadveh_cmd.cpp:4563, train_cmd.cpp:3629, ship_cmd.cpp:331, aircraft_cmd.cpp:517, aircraft_modular.cpp:1053 |
| Crew need by mode (`PeepCrewNeed`) | yes | ../peeps-drivers.md |
| Drivers for company vans | decided-no | ../design/drivers-and-vans.md:139 |
| Fuel charge by distance, every mode | yes | roadveh_cmd.cpp:4878, train_cmd.cpp:7288, ship_cmd.cpp:466, aircraft_cmd.cpp:1661 |
| Fuel fill at depots, owner checked | yes | peep_fuel.cpp:454-522 |
| Power fill at a hangar | decided-no (no electric planes) | ../peeps-fuel.md |
| Fuel off running cost at the right pace | no, finding 1 | figures.py:897 |
| Wear and double wear while due, every mode | yes | vehicle.cpp:380-449 |
| Wear for vans, battery bus exception | decided-no | vehicle.cpp:2889, ../design/electric-bus.md |
| Service at a short depot (refused stays due) | yes, the depot shows "Mechanics: x of y", the vehicle only its old service date | peep_depot.cpp:395-428, STR_DEPOT_WORKERS |
| Helicopter service at a helipad gated by staff | yes | aircraft_cmd.cpp:1703 |
| Pace: road, tram, train, ship | yes | ../design/longer-peep-day.md:121 |
| Pace: aircraft | decided-no | ../design/longer-peep-day.md:108 |
| Fare matched to each mode's pace | no, finding 2 | ../design/longer-peep-day.md:162 |
| No running cost while idling in a depot, every mode | yes | roadveh_cmd.cpp:4655, train_cmd.cpp:7185, ship_cmd.cpp:1483, aircraft_cmd.cpp:2291 |
| Overnight handover and riders off, any line vehicle | yes (mode-free) | economy.cpp:1868, peep_line.cpp:2336 |
| Relief stop and hiring reach 48 tiles | yes | peep_driver.cpp:32, 608-646 |
| Replace fleet moves the crew, need recounted | yes | peep_driver.cpp:507-517, autoreplace_cmd.cpp:639 |
| Short depot costs (double wear) | yes | ../design/company-jobs.md:15 |
| Short station, airport, dock costs (slower loads) | yes | ../design/company-jobs.md:16, 64 |
| Short HQ costs | decided-no, empty stops mail (finding 6) | ../design/company-jobs.md:71 |
| Trucks rule skips trams, buses, vans | yes | peep_council.cpp:1914, 1961 |
| Quiet nights: trains and landings only | decided-no for road | ../design/council-rules.md |
| Tender: lowest bid holds 36 months, rival can take it | yes | ../design/council-rivalry.md |
| Lobby price against what the rule pays | no, finding 3 | ../design/council-rivalry.md:45 |
| Sponsor refunds on close and on merger | decided | ../design/council-sponsor-sites.md:177, 188 |
| Vans free (no price, running, fuel, wear) | decided | ../design/drivers-and-vans.md:139 |
| Rules branch on human against AI | none, same rules | grep of `is_ai` in peeps/ |
| PeepsAI bids, lobbies, sponsors | decided-no | ../design/council-rivalry.md:9 |
| Liked company counts only between companies | yes | ../design/company-ratings-liked-company-order.md:3 |

Where this meets the sibling audits: industry crews, freight share, power credit and stores are `rules-freight`'s side;
peep fares by trip, mood from rides and the people side of ratings are `rules-people`'s.
