# Council rules, quiet nights, barriers and stopping trains (build spec, 2026-11-19)

Current rules: [Council](../systems/council.md). This page records how they were decided.

The user agreed the rules on 2026-11-16 ("i like your rules", [council-wishes.md](council-wishes.md)) and asked to
go on with them on 2026-11-19 ("nice, continue"). Trucks off the old centre is built
([council-first-wishes.md](council-first-wishes.md)). This page builds three more. Clean centre has its own
page, [council-clean-centre.md](council-clean-centre.md). Every number here is my default, to be tuned by playing.

## Facts the rules rest on (read 2026-11-19)

- `CouncilKind` is saved as a raw byte, so new kinds append before `End`. `COUNCIL_WEIGHTS` holds the character
  weights in tenths, `COUNCIL_NEVER` for never.
- A level crossing's barred bit is saved in the map (`m5` bit 5). Only `UpdateLevelCrossingTile` and the adjacent
  crossings unbar in `train_cmd.cpp` write it. `GetTileOwner` on a crossing gives the rail owner, `GetTownIndex` the
  road tile's town.
- A train's front enters a new tile in `TrainController` (`v->tile = gp.new_tile`), and once more where it leaves a
  tunnel or bridge. A hook there needs two calls, as the road hook does.
- `BeginLoading` is the only event of a stop. A train passing a station without stopping raises nothing.
- `AircraftLandAirplane` is the one landing event of classic and modular airports. `AirportGetNearestTown` gives the
  town that hears an airport for both kinds, with `GetAirportNoiseLevelForDistance` the noise it hears.
- A peep day is 43,200 ticks, a peep minute 30. The game has no 23:00 to 6:00 helper.
- The town zone radii stop growing at 11 tiles, so a big town's radius covers only its core. No per tile map of a
  town's built area exists. `OnPeepHouseBuilt` and `OnPeepHouseRemoved` see every house come and go.

## Near homes

- A tile is near homes when a house tile lies within 2 tiles of it (a 5 by 5 square). This is a town's built area
  for all three rules. Its town is the town of the nearest such house.
- Kept as a bit per tile, set and cleared from the house hooks and rebuilt from the map on load, so it is never
  saved. `check_caches` compares it with a fresh rebuild.

## The three rules

| | quiet nights | barriers | stopping trains |
|---|---|---|---|
| title | Quiet nights | Open level crossings | Trains stopping here |
| raised from | 1,000 residents | 1,000 residents | 300 to 1,999 residents |
| allotment | 10% | 10% | 15% |
| trade | 1 | 1.5 | 0.5 |
| port | never | 1 | 1 |
| works | 0.5 | 0.5 | 1 |
| resort | 2 | 1 | 1.5 |
| country | 1.5 | 1 | 2 |
| university | 0.5 | 1 | 1.5 |

Each is a rule. It is raised as the trucks rule is, from a score of a quarter. It is never tendered and is open to
lobbying under its own size condition. It never ends except where said below. A town takes one lobbied rule past
its count at a time ([council-rivalry.md](council-rivalry.md) Lobby), so a full town with a lobbied fifth item pays
out at most 100% of its budget. Only a village that kept its stopping trains rule while it grew past 5,000 can reach 105%.

## Quiet nights

- Night is 23:00 to 6:00 by the peep clock.
- A night event is a landing at an airport the town hears (its nearest town by the noise rules, with a noise level
  above 0), or a freight train whose front enters the town's near homes tiles from outside. A freight train has no
  vehicle that carries passengers. Mail trains and light engines count as freight.
- Counted per company, by night and by day, in every town with a council, since the figure also raises the rule.
  A train that leaves the near homes tiles and enters them again, past a park or a river, counts again.
- Limit: 2 a night plus 1 per 5,000 residents, set when raised. Score: night events a night over the limit.
- Kept pays the allotment, split by each company's day events in the town. With none, nobody is paid.
- Broken: each night event over the limit costs the allotment over a month of nights at the limit, charged by each
  company's share of the night events. At twice the limit the fees equal the allotment.
- Now: "5 a night of 2". On the map: a ring round each airport the town hears.

## Barriers

- A crossing counts when its tile is near homes. Its town is its road tile's town.
- Barred time counts from the bar to the unbar, in peep minutes, per crossing over the month. A crossing barred at
  the review carries its open time into the next month. The open starts are saved.
- The figure is the worst crossing's barred minutes an hour, averaged over the month's hours.
- Limit: 15 minutes an hour at each crossing. Score: the worst crossing's minutes over the limit.
- Kept when no crossing is over the limit. Pays the allotment, split by each company's passenger train stops in the
  town, so a company that built a bridge over one crossing earns while the town has another.
- Broken: each barred minute over the limit costs the allotment over a month of minutes at the limit, charged to
  that crossing's rail owner. One crossing at twice the limit costs the allotment.
- Now: "34 min an hour at the worst crossing, of 15", or "no crossing". On the map: a ring round each counted
  crossing.

## Stopping trains

- A pass is a passenger train whose front enters the town's near homes tiles from outside. A stop is a passenger
  train that begins loading at a station whose walk zone reaches the town's homes or centre, the test the train wish
  uses. Both per company.
- Raised when the passes a day are at least 4. Score: the passes that did not stop a day, over the wanted stops.
- Wanted: 4 stops a day plus 1 per 250 residents, at most the passes a day when raised.
- Kept (stops at or over wanted) pays the allotment, split by stops.
- Broken: the fees sum to the allotment times the stops short over the wanted, charged by each company's passes
  without a stop (its passes less its stops, never under 0). With no train stopping the fees equal the allotment.
- Ends after 12 months in a row with no pass, since the line is gone.
- Now: "3 stops a day of 8". On the map: a ring round each station that reaches the town.

## Shared counts and save

- Train stops per company and town serve both barriers and stopping trains.
- Saved in `PEEP` at v95: the night and day events, passes and stops per town and company, each counted crossing's
  barred minutes this month and its open start. A company handover moves its counts, a gone town drops them.

## Build order

One step: the near homes bits, the three hooks (train tile entry, crossing bar and unbar, landing), the kinds with
their review, the strings, outlines and lobby rows. Checked on the standing save by the console, a sync test of 16
months for the save change, and the bench.

## Built

- Built on branch `council-rules` at save v95. The code is in [peeps-council.md](../peeps-council.md) Rules.
- A stop counts in the station's own town as well, when its walk zone holds the town centre.
- A tie between two nearest houses goes to the first one found.
- A train counts on entry only from a tile that is not near homes. At a bridge or tunnel exit, the tile it came
  from is the entry head.
- A crossing record lives until the tile stops being a crossing. It is dropped when barred while no longer near homes.
- The limit and the wanted stops are set at the raise. A lobby raises the rule at any score.
- A rule stays when the town shrinks below its raise size. It goes only with the council, under 300 residents.
- The barred time is counted in game ticks, not peep minutes. Barred ticks over the month's ticks give the same
  minutes an hour.
- A review compares exact counts against the limit. The Now figure rounds toward the side the review found:
  night events and barred minutes round up, stops round down.
- A crossing removed takes its month's barred time with it. The game refuses the removal while a train is on it.
- Fees for a crossing over its limit have no cap, as for trucks.
- The noise rules never bring a heard airport's noise to 0: past a reach they floor it at 1. A town hears an airport
  while the distance over the tolerance step (8 tiles plus 4 per council tolerance) stays under the airport's noise
  level. Helicopter landings count too.
- A barriers rule in a month with no crossing in the town has nothing to keep and pays nothing (user, 2026-12-03).
  It still reads as kept, and its Now reads "no crossing". The other rules pay by work done that month (freight
  delivered, day events, clean bus days, stops), so they already pay nothing with none.
