# Clean old centre (build spec, 2026-11-19)

Current rules: [Council](../systems/council.md). This page records how they were decided.

The user agreed the rule on 2026-11-16 ("i like your rules", [council-wishes.md](council-wishes.md)): diesel buses
in the old centre pay a daily fee, electric buses and trams none, from a city's size. It waited for a battery bus,
which the set now sells ([electric-bus.md](electric-bus.md)). It is shaped like the trucks rule
([council-first-wishes.md](council-first-wishes.md) Trucks off the old centre). Every number here is my default, tuned
by playing.

## Facts it rests on (read 2026-11-19)

- `OnPeepCouncilRoadEntered` runs when a road vehicle's front enters a tile, and where it leaves a tunnel or bridge
  (`roadveh_cmd.cpp`). It already tests `InOldCentre` first, one lookup a tile.
- `RoadVehicle::IsBus` is a road vehicle with a passenger cargo. `IsPeepBatteryVehicle` is a road vehicle, not a
  tram, whose consist burns power. `IsCompanyVan` marks the vans the game drives.
- `PeepCouncils::town_kinds` and `held_kinds` hold a bit per kind in a `uint8_t`, and the 8 kinds fill it. They are
  rebuilt from the items, never saved.
- Allotments are train 30, waits 25, stop 10, workers 20, trucks 15, quiet nights 10, barriers 10, stopping trains
  15 (percent). A town from 5,000 holds 4 items and can be lobbied for a fifth.

## Who counts

- A diesel bus is a company road vehicle, not a tram, that carries passengers (`IsBus`) and is not a battery bus.
  The coach counts, since it is a diesel bus in the street. Company vans and mail vans do not count.
- A clean bus is a battery bus or a tram that carries passengers.
- The unit is a bus day, one vehicle seen in one town's old centre on one peep day, however often it enters. The
  fee is a daily fee, so a frequent line pays for its buses, not for each pass.
- Seen on any old centre tile its front enters, at the same hook as trucks, out of a tunnel or bridge too, so a bus
  that leaves a depot inside or is still inside at midnight counts its day. A set of the town and vehicle pairs seen
  today keeps a second tile from counting, each pair diesel or clean as the bus was when first seen. A sold bus drops
  its pairs, and an autoreplaced one hands them to its replacement, so a diesel bus replaced by a battery bus before
  midnight still counts its diesel day.
- The seen pairs count at the peep midnight that ends their day, which also adds a day to the town's closed days.
  A month holds 3 to 5 peep midnights at day length 76, so the review weighs whole bus days against whole days.
  Weighed against the month's ticks instead, a company at exactly its limit was fined and shown over it. From day
  length 20 down a month can close no day, and its review then gives no verdict.
- Counted per town and company, the diesel and the clean bus days apart, in towns from 9,000 residents and in any
  town holding the rule. The figure also raises the rule, so counting starts a tenth under its size.

## The rule

- Title "Clean old centre". The councils list kind reads "Clean old centres".
- Raised from 10,000 residents, and only while a battery bus is on sale to at least one company. Before the set
  sells one, or once every battery bus is off sale, no town raises it and none can be lobbied for it. An item
  already held stays.
- Limit: 2 diesel buses a day plus 1 per 5,000 residents, set when raised. That leaves room for a coach line and a
  few old buses while a company replaces its fleet.
- Score: diesel buses a day over the limit, as for trucks, so it is raised from a quarter of the limit.
- Allotment 10%. With train, waits, workers and trucks a full city pays out at most 100%, as before.
- Weights in tenths by character: country 5, trade 15, port 5, works 5, resort 20, university 15.
- Kept (diesel bus days at or under the limit times the month's closed days) pays the allotment, split by each
  company's clean bus days in the old centre. With none, nobody is paid.
- Broken: each diesel bus day over the limit costs the allotment over the month's bus days at the limit, charged by
  each company's share of the diesel bus days. At twice the limit the fees equal the allotment. No cap, as for
  trucks.
- Now: "6 diesel buses a day of 4". Met while kept. A rule never ends.
- On the map: the old centre's dashed outline, on hover as the others, and while a road vehicle's orders or a road
  build tool are open in that town, as the trucks rule shows it.
- Lobbying follows the other rules, under the size and on sale conditions above.

## Save

- `XSLFI_PEEPS` 97: the diesel and clean bus days per town and company, today's seen pairs and each town's closed
  days. A company handover moves its counts, a gone town drops them. An older save loads none.
- The kind masks widen to `uint16_t`, with the static assert at 16 kinds. They are not saved.

## Build order

One step: the kind and its weights, allotment and strings, the counting at the road hook with the midnight clear,
the review, the on sale test, the outline and lobby rows, the save. Checked on the standing save by the console
with a forced item in a city that PeepsAI's buses cross, some buses cloned as battery buses
(`peeps_line clone ... engine <id>`), a sync test of 16 months for the save change, and the bench.

## Built

Merged 2026-11-19 (jgrpp 424930bc87, v97). Departures from the spec above:

- The outline also shows while the tram build toolbar is open in the town.
- News reads "{TOWN} council wants a clean old centre, with few diesel buses" when raised, and "<company> keeps
  {TOWN}'s old centre clean" when met.
- A console raise skips the size and on sale checks, so a test can force the rule in any town.
- Checked on the standing save: two companies at exactly the limit kept and unpaid, over it fined by share, a tram
  company paid, battery clones counted clean once a day, a company merge and a bankruptcy. A town under 10,000 and a
  bus out of a tunnel were checked by reading the code only.
