# Peeps save chunks

What the mod saves and where, the version rule and the timer wheel, split from [peeps-code.md](peeps-code.md).

## Version

- `XSLFI_PEEPS` (`sl/extended_ver_sl.cpp`) holds the last merged number under Version claims. The count restarted at 1
  on 2026-12-03 (user: nothing from the prototype's first day to that date is needed), so no loader holds a branch for
  an older layout.
- A save from before the restart carries a version up to 121, and one above today's number is refused: "has version
  120 of feature 'peeps', but the maximum supported version is 5". Rebuild a test save, never convert one. Known
  limit: a save from the prototype's first builds carries a number in use again, so it passes this test and fails on a
  length check instead.
- Version numbers on the design pages' Built lines (v20 to v121) count the format before the restart. No code reads
  them.
- A save with no peeps data still loads, the title game and a stock save among them. It has none of our chunks, every
  table field below keeps its default, and `afterload.cpp` runs what such a save needs under
  `SlXvIsFeatureMissing(XSLFI_PEEPS)`: fields become their own tile type, each farm takes a front and a size, towns
  take their zone steps and characters, the yearly expenses spread from 13 or 15 rows to 17, breakdowns clear and
  service intervals turn to time, and the yard bits clear on road stops. `AfterLoadPeeps` then populates the towns.
  Known limit: a stock save's farms keep the fields stock JGR planted, so `peeps_farm check` reports a split-off
  tile on about half of them. No game of ours starts from one.
- A layout change takes the next number, claimed under Version claims. The new field reads under
  `SlXvFeatureTest(XSLFTO_AND, XSLFI_PEEPS, N)` or `SlXvIsFeaturePresent(XSLFI_PEEPS, N)` and an older save takes a
  default, with no repair code (AGENTS.md). A block added to `PEEP` goes last in the chunk.

## Chunks

All seven are RIFF chunks listed on the `XSLFI_PEEPS` line, so a build without the mod skips them.

- `PEEP` (`sl/peep_sl.cpp`): the peeps and every block below.
- `LINE` (`sl/peep_line_sl.cpp`): lines, their plans by kind of day, the running day and the one before, riders by hour
  and which vehicle holds which departure
  ([lines-code.md](lines-code.md) Save).
- `WALK` (`sl/peep_walk_sl.cpp`): the ready flag, each station's walk zone (box and half tiles), the pending marked
  tiles and stations ([walk-zones-lights.md](walk-zones-lights.md)).
- `RLIT` (`sl/road_light_sl.cpp`): each traffic light ([road-lights-code.md](road-lights-code.md)). Its last byte is
  the side of its key tile its two-tile box's other tile lies on, or 0xFF for one tile. The light index and the shape
  check read it, never the map's box alone, so a box that formed or split shows to every client at the same tick. Each
  waiting arm's trip and edge turn bits ride in the high nibbles of the conflict and room bytes.
- `GRNS` (`sl/peep_green_sl.cpp`): every town zone, its town, kind, front and box.
- `AWND` (`sl/peep_wind_sl.cpp`): the wind's direction and the ticks to its next turn
  ([airports-atc.md](airports-atc.md) Wind).
- `WDEP` (`sl/water_depth_sl.cpp`): the depth array, one byte a tile ([water-depth-code.md](water-depth-code.md)).

## The `PEEP` chunk

`Save_PEEP` writes through `SlAutolength`, and `Load_PEEP` reads the blocks in this order, each loader taking the
bytes left and returning what it read. Every count is checked against the bytes left before its records are read, and
the chunk must end exactly after the last block. Each block's record size is a `*_BYTES` constant beside its loader,
with the fields in its comment.

1. Header: the peep count, the base tick event times are relative to, and the `PeepWorld::random` state. Then each
   peep's record, its fields written together, since one array per field made saves bigger.
2. Commutes: today's and tomorrow's matrix, the reach groups by station and the group jobs.
3. The ledger: per trip its riders, which must be the peeps in state `Riding`.
4. Leisure, family (`LoadPeepFamily`) and tour (`LoadPeepTour`) origins and tables, then the moods and misses
   (`LoadPeepMood`) and the stranding debts.
5. Crews, empty homes, stores, company shares, ware shelves, power, grocery parts, building sites, containers and
   corridors ([peeps-industry.md](peeps-industry.md), [peeps-towns.md](peeps-towns.md)).
6. Company jobs ([peeps-company-jobs.md](peeps-company-jobs.md)): depot jobs, station jobs with the aircraft bases,
   the company marks, industry orders, held jobs, waits, linked rates, rosters with each served station's hours, and
   the station traffic.
7. Drivers and company vans ([peeps-drivers.md](peeps-drivers.md), [peeps-vans.md](peeps-vans.md)).
8. Councils ([peeps-council.md](peeps-council.md)): items with their riders, earned sums and tenders, the month's
   counters, each town's earned sums, the rests, the lobby rests, the sponsorships, the rule counts with the counted
   crossings, the bus days and the industry rests. The near homes bits and the kind masks are never saved.
9. Fuel ([peeps-fuel.md](peeps-fuel.md)): each vehicle's fuel, the depot and fuel farm tanks, the power credits and
   the market. A tank of a depot or station that no longer exists fails the load.
10. Errands, then the restaurants with a flag set ([peeps-errands.md](peeps-errands.md)).
11. Sent homes ([moving-house.md](design/moving-house.md) C): each house a sleeper town started for a city's growth
    step. An entry goes when the house fills, when its site is cleared or when the city is deleted.
12. Crew boats with the platforms and the fish farm workboats, then the port boats and escorts
    ([peeps-vans.md](peeps-vans.md)). `AfterLoadPeeps` drops a boat whose vehicle is gone.
13. The supplier switches ([freight-stop-reach-blueprint.md](design/freight-stop-reach-blueprint.md)).
14. The freight book: every vehicle's plan per cargo, then the last run per pickup, from version 6
    ([freight-book-code.md](freight-book-code.md)). Its sums are worked out on load.
15. The freight waits: each waiting vehicle without a line, its state and since when, from version 6.
16. Private cars that are out ([peeps-cars.md](peeps-cars.md)), from version 8. A driving car whose vehicle is gone
    loads as lost, and its owner gets a lift home.

Load rebuilds the timer wheel without riding peeps. `AfterLoadPeeps` fits what loaded to the map and the sets as they
are now (a crew whose industry moved, an industry with no crew, a store whose type went), which also covers a set
change between save and load.

## Fields in the game's tables

Each reads under `SlXvFeatureTest(XSLFTO_AND, XSLFI_PEEPS)`.

- Vehicles (`sl/vehicle_sl.cpp`): `wear` and `kept_on_arrival` on every vehicle. Road vehicles add `layby_station`
  and `layby_wait`. Ships add `berth_station`, `berth_tile`, `berth_wait`, `berth_len`, `berth_side`,
  `catch_industry`, `catch_station`, `catch_today`, `load_cap_need` and `load_cap_stale`. Aircraft add `mod_phase`,
  `mod_leg`, `mod_dir`, `mod_threshold`, `mod_path`, `mod_runway` and `mod_landings`
  ([airports-planes.md](airports-planes.md) Save).
- Towns (`sl/town_sl.cpp`): `satellites`, `districts`, `founder`, `peep_founding`, `peep_far_shoppers`,
  `zone_steps`, `character`, `home_misses` and `growth_retry`.
- Stations (`sl/station_sl.cpp`): `name_district`, `name_neighbour`, `built_for`, and each cargo's `arrivals`.
- Cargo packets (`sl/cargopacket_sl.cpp`): `peep_trip.from`, `peep_trip.to` and `council_counted`.
- Link graph jobs (`sl/linkgraph_sl.cpp`): each `TourTown`'s `restaurants`.
- Industries (`sl/industry_sl.cpp`): each product's `store`, and `farm_front` and `farm_size`.
- Companies (`sl/company_sl.cpp`): `yearly_expenses` holds 3 years of 17 rows.

## Map bits

The map chunks carry these, so no chunk of ours does.

- Fields are their own tile type (`TileType::Fields`, [farm-fields.md](design/farm-fields.md)).
- m8 bits 0..3 of a normal road tile hold its diagonal pieces and bits 4..5 a lone piece run's way
  ([roads-diagonal.md](roads-diagonal.md)).
- m7 bit 5 of a road stop tile is the yard flag and bits 6..7 its facing ([peeps-roads.md](peeps-roads.md)).
- m8 bit 7 on a modular runway tile ([airports-atc.md](airports-atc.md)).

## Timer wheel

- The wheel has 131,072 slots, more than 2 peep days, held on the heap, a list per slot linked through
  `PeepWorld::wheel_next`, an array of its own, so a slot walk reads 4 bytes a peep (AGENTS.md Determinism for its
  order).

## Version claims

Each `XSLFI_PEEPS` number is claimed here, one line each, before any branch uses it. This list is the only place a
number is settled, so claim by committing a line here, never by message. Take the number after the last line. A branch
that merges after a higher number keeps its own, but a save made while a lower number is still missing loads wrong once
it merges, so rebuild test saves then and freeze play/ only with no gap below its number.

- 1: the prototype's format as of 2026-12-03, merged.
- 2: industry giants (`Industry::work_share`, `Industry::month_worked`), branch `giants`.
- 3: one demand rule (`PeepLinkRate` asked, buyers and their kind, sales dropped), branch `demand-rule`.
- 4: where a need goes (each power credit's draw average and today's draw), branch `need-goes`.
- 5: school told apart from work in the missed trips (a ride kind after the 8 the shares count), and a 24th
  reason for a missed trip, home too late, merged.
- 6: the freight book (each vehicle's plan and when a cargo last left a stop), merged.
- 7: line names (a line's town, letters, number, the place it is named for and whether it ran round then).
- 8: private cars (each car that is out: its peep, kerbs, phase and vehicle), merged.
- 9: shifts in a row missed or over an hour late (`PeepSeat::bad_shifts`), when a line's runs reach each stop
  (`Line::stop_ticks`), its departures no vehicle takes (`Line::uncovered`) and how often lines run over each edge of a
  link graph job (`headways`), merged.
- 10: unused, car parks moved to 12.
- 11: line periods (a line's plans for weekdays, weekend and festival, its running day and the one before, the kinds of
  the days ahead, its riders by hour and the buses that give way at an end stop), merged.
- 12: car parks (the bay each car holds, its search for a place, residents' cars, and the month's sums of parked cars,
  passes and cars lacked that councils pay by), branch `car-parks`.
