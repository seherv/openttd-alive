# Longer peep day

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Agreed 2026-11-02 (user). Read before changing the peep clock's tick rate, the walking pace, or any rate between what
people do per peep day and what the engine does per tick.

## Why

- At 11 ticks a peep minute a day took about 7 real minutes, and a walker crossed a tile in 0.6 seconds, faster than a
  bus on a 50 km/h town street (1.1 seconds).

## Decided

- A peep minute is 30 ticks, so a day takes about 19.5 real minutes (user asked for about 20).
- A walker takes 74 ticks a tile, 2 real seconds (user), so a bus on a town street is about twice as fast. On the clock
  a tile takes about 2.5 minutes, and the longest walk (10 tiles) about 25.
- New games use day length 76, so a year keeps about 48 peep days and July and August about 8. A year takes about 15.5
  hours of play. The play openttd.cfg and the standing test save change with it, so a test month still covers about 4
  peep days.
- Reach stays in tiles: the ride limits (outing, tourism day trip, tourism one way, the untimed link pace) keep their
  tick values, so people travel as far on the map as now and the planner looks no further. Rides look shorter on the
  clock: a 20-tile commute by a 160 km/h train shows about 17 minutes instead of 47.
- Times of day stay in clock minutes: leaving times, shifts, opening hours, the night.
- Money: running costs are charged per tick (`DAYS_IN_YEAR * DAY_TICKS`) at any day length, and people make 2.7 times
  fewer trips per tick. Passenger fares rise by 30/11, so a bus earns per tick what it does now.
- Goods: what people use and industries make a peep day is the real amount for a day (user, 2026-12-08: "drop the
  factor and make that a native amount yeah, no need to adjust things, we're building a prototype"). Until then it was
  30/11 of it, so shops took the same deliveries per tick as on the 7-minute day, and every daily figure read 2.7
  times real life. Freight per tick fell to 11/30 with no change to freight pay.
  - Fuel still burns by distance against oil that now comes at 11/30 the pace, so a network whose fuel market was
    balanced reads 2.7 times the burn, and its price factor (the square root of burn over supply) sits at its 1.5 top.
  - Factory rooms fell alike: a small dairy holds 15 t of milk (3 days of its 5 t), under a 26 t semi's load, and a
    delivery past the room stays aboard.
- At any moment stops, buses and streets hold about 2.7 times fewer people, and a rush hour lasts 2.7 times longer in
  real time (user accepted, 2026-11-02, over a 14-minute day).
- The build checks, on one save before and after: passenger income per bus per tick, and goods delivered against goods
  bought per tick.

## Built

- Built in jgrpp 00cd5d39fb and fa9bc30a3a, fare d3e39fb: `PEEP_TICKS_PER_MINUTE` 30 (a day 43,200 ticks) and
  `PEEP_WALK_TICKS_PER_TILE` 74, each its own constant. The ride limits are ticks: outing 9,240, tour day trip 7,260,
  tour one way 15,840, untimed links 30 a tile at stock pace, and so are the tour sights' and the leisure reach, the
  line depot margin and turnaround and the ticks a train at 1 km/h takes a tile. The pace ones scale with faster vehicles
  (below). Line lateness and idling stay clock minutes.
- Foods, wares, meals, a resident's coal, the producer table and a factory's base pace and size limit are real daily
  amounts used as they are a peep day. Building materials stay per person a new home holds, since town growth sets
  their pace. Days of stock (warehouses, shelves, contractors) stay days.
- The passenger fare was £5.45 over 30 tiles (`price_factor` 36.37), lowered for faster vehicles (below). The timer
  wheel has 17 bits, on the heap, and `XSLFI_PEEPS` 51 drops an older `PEEP` chunk. New games default to day length 76.
- Breakfast at the bar leaves 8:30 to 10:15, not 10:30, so a stay and two long walks still end before tapas time.
- A light's press ring has 24 tick buckets, not 8, so it reaches 41 tiles of walk and a shopper's 20 still presses.
  Test scripts that make new games pin day length 1, as before.
- The standing save was resaved at day length 76: its peeps were dropped and populated afresh, which set every town's
  founding size to its residents, so no town was past it (615 residents were) and power use read 0. It was saved again
  after `peeps_founding all 99`: 2,077 residents sit past founding sizes and 13 power stations burn 14.1 t of coal a day.
- Measured on the standing save, before (day length 28, 11 ticks a minute) and after (76, 30):
  - Rides: 0.21 to 0.22 boardings a tick before, 0.09 after. Bus fares 0.351 a tick over 29 buses before, 0.327 over
    33 after (0.012 and 0.009 a bus), with 7.5% fewer residents after the repopulation.
  - Coal: 4.07 kg a day per resident past the founding size before, 10.8 kg after (founding sizes set to 99% for the
    check), 0.26 and 0.25 g a tick.
  - Kids riding to another town: 0 both. Walker 74 ticks a tile against a bus's 41 on a 50 km/h street.
  - A day at normal speed (27 ms a tick) 7.1 real minutes before, 19.4 after. Peep tick cost 34.2 us before, 21.8 to
    24.3 after in the play test; the bench (day length 1) 7.99 s before, 6.98 s after, stock 3.0 s.
  - regress.sh (sync 4) 309 s before, 306 s after: the play test at day length 76 takes 137 s against 79 s, still
    under the sync test's 304 s. At day length 1 the sync test's 4 months cover 0.2 peep days, against 0.56.

## Walk pace kept (user, 2026-11-17)

- The drivers work raised the question of whether peeps should walk slower. On the clock a walk is a real 5 km/h at a
  tile of about 200 m. Peeps pick walking by tiles (`WalksTo` within `WalkTiles`), so a slower walk puts nobody more on
  a bus. The user kept 74 ticks a tile and asked for faster vehicles instead.

## Faster vehicles (user, 2026-11-17)

- On the clock a walker does 24 tiles an hour, a bus on a 50 km/h street 44 and a moving van about 60, so a bus goes 1.8
  times as fast as a walker. In a real town a bus moving at 30 to 40 km/h goes about 7 times as fast. With the walk and
  the 20-minute day kept, faster rides need vehicles that move further each tick than stock.
- Directions, a bus on a 50 km/h street at 27 ms a tick:

  | | On screen a tile | On the clock | Bus over walker | Cost |
  |---|---|---|---|---|
  | A keep | 1.1 s | 44 tiles an hour | 1.8 times | none |
  | B twice | 0.55 s | 88 | 3.6 times | the list above |
  | C three times | 0.37 s | 132 | 5.4 times | the list above, and fast trains look like fast-forward |

- A probe of B with nothing else changed (afe94b30ce) found that realistic braking stopped no train at a station. A
  stop is refused above speed 15 (station_cmd.cpp), and the braking curve still assumed the stock distance a tick.
  The user saw GIFs at normal zoom, Mota de los Líquenes 07:58, before and after.
- Agreed (user, 2026-11-17): build B in full with ride limits kept in time. People ride farther on faster vehicles, as
  real people do, and the planner looks further. The build rescales the pace constants above from measured ticks a
  tile. Default for review: the passenger fare drops so a bus earns a tick about what it does now, as the longer day
  did.
- Speeding up (user, 2026-11-17): "the speed is fine", but speeding up looks ridiculous at twice the pace, so soften it.
  Sent to the build as the default: on screen a vehicle gains speed at the stock rate, so the speed change a tick
  halves. Reaching the doubled top speed takes twice the ticks and about 4 times the ground. Straight town roads to give
  vehicles room are on [roads-town-streets.md](roads-town-streets.md) Straight runs.
- Braking (user, 2026-11-17): "you can do realistic curves but adjusted factors. it makes sense that they have to
  prepare beforehand to brake but it's not necessary to make it like fully realistic, though i place signals with
  enough spacing anyway". Default sent to the build: braking keeps the stock speed change a tick, so a train stops from
  top speed in about twice the stock distance, and realistic braking plans its curves with that.
- Braking feel (user, 2026-11-17): "faster vehicles look nicer in the gif but the braking is still a bit too
  violent. acceleration looks fine to me". The two differ: speeding up looks like stock on screen, slowing for curves and
  limits looks twice as firm. The harsh part is that a road vehicle never brakes before a stop: its speed drops to 0 in
  one tick at its own stop (`BeginLoading`), a red light or a red road signal (`RoadFindPathToDest`), so the drop on
  screen is twice stock. Directions:
  - A: a road vehicle slows before its own stop, a red light or a zebra with walkers, at 1.5 times its speed-up rate,
    and slows for curves and limits at half the rate a tick. Trains keep theirs. About 30 ticks a stop, so the road
    pace is measured again.
  - B: the brake divisor 2 for every vehicle. Curves and limits soften, road vehicles still stop dead, and a train
    plans a stop from top speed in about 113 tiles, not 56.
  - C: A, and a road vehicle also slows for the tail of a standing queue.
  - My pick was A, since in a queue each vehicle keeps the speed of the one ahead.
  - Picked (user, 2026-11-17): "for breaking i want c". C, built on `speedprobe` before it merges.
- Planes (user, 2026-11-19): stay at stock speed, "they're plenty fast already and they'd look like a blur".

## Faster vehicles built

- Built 2026-11-19 in jgrpp 7c51173fcb to b800beb903, fare £4.17 in industryset. Code map:
  [peeps-code.md](../peeps-code.md) Vehicle pace.
- Every ground vehicle and ship advances twice as far a tick. Speeding up gains speed half as fast a tick, so on screen
  it gains pixels at the stock rate. Trains and ships brake at the stock speed rate, so a train stops in twice the stock
  distance and realistic braking plans its curves with that. Road vehicles slow for bends, limits and bridges at half
  that rate a tick.
- Braking C: a road vehicle slows at 1.5 times its speed-up rate before its own stop, a red light, a zebra with walkers,
  a red road signal and the tail of a standing queue. It looks 16 tiles along its path, so a 130 km/h coach slows
  smoothly too, through tunnels and bridges and down the arms of an unplanned junction near its destination.
- Paces: road vehicles 60% of stock, trains 78%, ships 52%, aircraft stock. Ride limits stay ticks. The van planner
  timed a leg at 32 ticks a road tile until it counted driving time ([peeps-vans.md](../peeps-vans.md) Rounds).
- Ships brake before their own dock at 1.5 times their speed-up rate, as road vehicles before stops, and dock at
  8 km/h (jgrpp ea75945939 and b0a35c4ec8, 2026-11-19). Stock and the doubled advance stopped them dead from top speed. The distance comes from the saved path cache,
  and near the dock, where the pathfinder empties it, from a search on water to the nearest docking tile.
- Ship pace, measured on the ship pace scene (`tools/shippace/`, [tools.md](../tools.md)), one Sunk Rock Ferry
  (32 km/h) trip a route, in ticks a tile, stock then built with dock braking:

  | Route | Tiles | Stock | Built | Share |
  |---|---|---|---|---|
  | Hop along the shore | 16 | 61.9 | 37.8 | 61% |
  | Inlet to the sea | 63 | 61.4 | 32.4 | 53% |
  | Open water | 121 | 63.6 | 32.7 | 51% |
  | Round an island | 121 | 68.2 | 34.7 | 51% |
  | Hovercraft, 112 km/h, open water | 121 | 19.0 | 12.4 | 65% |
  | 3 ferries to a station with 2 docks | 18 | 62.2 | 37.1 | 60% |

  The four single-dock ferry trips take 20,799 ticks stock and 10,797 built, 51.9%, set as 52%. Without the braking
  they took 50.9%. A ship covers a tile in half the ticks once at speed, and speeding up and braking at the stock pixel
  rate add the rest, most on short hops and fast hulls.
- A blocked road vehicle on the original model retries half as often, since it regains speed softer. So the backstop
  that lets it drive through the one ahead counts half the stock retries and keeps its stock wait. Uncounted, vans
  waited twice as long, up to 6,463 ticks late. On the realistic model its kick-off speed retries each tick, as stock.
- On the original model a downhill step gains a quarter of the stock speed, as a climb loses a quarter.
- Measured on the standing save over 4 peep days, the `peeps` tip against the build. Runs repeat to the tick and only
  timings vary:
  - Stop to stop, a bus: realistic model 45.2 ticks a tile to 25.6, original 47.1 to 30.0. A train 13.3 to 10.2.
  - A bus from a stop to 50 km/h: realistic 43 ticks and 0.6 tiles to 86 ticks and 2.2 tiles, original 124 ticks and
    0.9 tiles to 208 ticks and 4.6 tiles.
  - Stops to 0 in one tick from over 40 km/h: realistic 10,969 to 1,285, original 10,676 to 1,219. Nearly all left are
    vehicles entering a depot, which drive in at speed as in stock. At their own stop 1 is left on the original model.
  - Boardings 0.256 a tick to 0.337 realistic, 0.245 to 0.315 original. Rides a median 29 tiles, 90th percentile 71
    to 72, both. Vehicles waiting for a crew 39 to 42 before, 54 to 57 after.
  - At the old fare a bus earned 1.31 times the fares a tick on the original model, 1.39 on the realistic one. Per
    tick on the original model: the human company's bus income 1.15 to 1.57 and fuel 0.19 to 0.26, the city AI's bus
    income 0.23 to 0.28, train income 0.15 to 0.16 and fuel 0.14 to 0.18. Running costs 0.21 to 0.20.
  - Vans: realistic model a median 44.9 ticks a Manhattan tile driven to 29.0, 9 of 313 arrivals past target to 6 of
    341. Original model 50.8 to 42.2, 9 of 322 to 9 of 340.
  - Game cost, counted in instructions since wall timings swung with the PC's load: a month on the original model
    takes 27% more, mostly since each vehicle moves two steps a tick. The braking cap is under a tenth of the build's
    total.
- Money: the passenger fare drops from £5.45 to £4.17 (`price_factor` 27.82), by the original model's 1.31. The
  realistic model's 1.39 would give £3.93. The sets' money table took the paces on 2026-12-03
  ([vehicle-set-figures-and-money.md](vehicle-set-figures-and-money.md) Retimed).
- Train test: a one-way 44 by 18 loop with 6 trains, path signals, 2 stations and a level crossing a bus line uses, 8
  months on a flat map:
  - Original braking: station stops 63 to 90, red signal hard stops 6 at a mean speed 15 to none.
  - Realistic braking: station stops 63 to 85, none refused, no red signal passed. Planned stop from top speed (329)
    28.2 tiles to 56.4.
  - Both: no crashes, no road vehicle blocked, trains held at signals for a moment only, bus arrivals up 27 to 58%.
    Top speed on the loop's straights fell (299 to 191 original, 240 to 162 realistic), since speeding up takes 4
    times the ground.
- Kept stock:
  - A drive from a stop line (a zebra's reach), since speeding up gains pixels at the stock rate.
  - A light's green hold.
  - YAPF's light and zebra penalties, like its other wait penalties.
- Level crossings without path signals close when a train reaches the next tile, so a road vehicle pulling on from rest
  has half the ticks it had. Stock crashes there at high train speeds too.
- The fare stays at £4.17, decided (user, 2026-11-19) in [town-needs-money.md](town-needs-money.md) Passenger pay
  by vehicle.
- Braking C at 1.5 times the speed-up rate, looking 16 tiles ahead, looks right (user, 2026-11-19, from a bus braking
  into its stop with a queue slowing behind it).
- Ship dock braking looks fine (user, 2026-11-19, from a ferry docking before and after). Its turn on the spot at
  the dock stays until tugs turn big ships at their berth ([ports.md](ports.md) Build plan).
- Defaults for review:
  - Speeding up at the stock pixel rate, braking at the stock speed rate, road vehicles half that for bends.
  - Level crossings closing a tile ahead of the train, as stock.
  - The paces 60%, 78% and 52%, ships from the ferry routes, short hops and hovercraft slower.
  - YAPF penalties stock.
- The original road model on the `peeps` tip before 3e9328a87d had stock peeps ride half as much, from a van speed
  cache bug that commit fixed. The figures above are on the fixed base.
