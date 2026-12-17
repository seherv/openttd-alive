# Producer store and pickup waits

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Status: built 2026-11-13, B without C (jgrpp 798b54e754 997716c25c).

## The complaint (user, 2026-11-13)

- An industry window reads "x a day (0% transported)", then a truck sent there reads "Waiting for <cargo>". The line
  gives the day's rate, not what is ready to load.
- "Why would it take like 14 hours to load a truck?" Proposed: producers hold a day's output ready, so a truck that
  arrives finds its shipment.

## Measured in the user's game

Villanueva del Toro save of 2026-11-13, game date 2020-02-17, day length 76, play build 052e74979e.

- Vehicle 0, a 3,000 L milk truck on full load, runs between Prados de Villanueva del Toro (dairy farm 223, 3 jobs,
  output 75%) and the Central lechera (dairy 523).
- The farm sends the stop 250 to 300 L a peep hour. The truck's round trip takes about 2 peep hours. Over 3 peep days
  each trip found about 400 L, then waited 9 to 13 peep hours at the farm. Loading itself takes minutes.
- With the truck's orders deleted, the stop kept every litre: 6,300 L in 22 peep hours, milk rating unchanged at 214
  of 255. `OnTick_Station` runs from `CallLandscapeTick`, once per day length step, so ratings update every 185 x 76
  ticks, 7.8 peep hours. The wait-time penalty starts after about a peep day and truncation only after several.
- Vehicle 3, the food van, sits stopped in its depot. The lechera makes dairy only from delivered milk, 3,000 L about
  every 12 h, so a dairy pickup there waits on the milk truck.

## What it means

- The wait is the truck's size against its loop. It can carry 3,000 L every 2 h, six times what the farm makes. A
  store ahead fills only the first trip: the truck empties it, and the next trip again finds 2 hours of milk.
- A served stop already acts as the farm's store. A truck that calls less often loads at once: a line with two
  departures a day at the farm, or full load off.
- Two real gaps. Output before any stop collects it is thrown away (`TransportIndustryGoods` clears `waiting`, and
  `MoveGoodsToStation` finds no stop), so the first truck of a new route finds only what was made during its drive.
  And no window says what is ready, or why a vehicle waits that long.

## Directions

- A, producer store and ready figure. Output no stop collects waits at the industry, up to N peep days of its output,
  and goes to the first stop that starts collecting, at its next hour. Past the store's room, output is lost as today.
  The industry window's production line says what is ready: the store, or once served, what waits at its stops from
  it.
- B, A plus the why in the status bar (my pick). A full load names the producer's pace, "Loading milk, full in about
  10 h, Prados makes 290 litres an hour". "None here" at a factory out of input names the cause, "Waiting for dairy,
  Central lechera has no milk".
- C, B plus a dispatch-on-load line mode: line trucks wait in the depot until the stop holds a load. Same trips, out of
  the way, and a lines change.

Agreed (user, 2026-11-13): the store holds 2 peep days of output, and the ready figure ends the production line. The
user wants B's why, and thinks a parked truck makes sense in some cases.

| Ready figure | Industry window |
|---|---|
| same line | Milk: 7,000 litres a day (0% transported), 3,600 ready |
| own line | Milk: 7,000 litres a day (0% transported) / 3,600 litres ready to load |

## C examined (2026-11-13)

- Parking exists. An empty freight vehicle on a Times line goes to a depot when its next departure is over an hour off
  and a depot is in reach ([lines-code.md](../lines-code.md)). Two farm departures a day park the milk truck between
  them. C adds only the trigger: leave when the stop holds a load.
- It earns its place where a clock cannot follow the supply: a factory whose output comes in lumps after deliveries,
  and a farm whose output grows with its crew. Real milk tankers run at fixed times, so Times is the realistic setup and
  the trigger is a convenience.
- What C bends:
  - Every timed part of lines reads departure times: the stop board, needs N, the strip's late rows, Fleet spacing.
    Each needs a branch. The board shows an estimate, needs N counts loads a day from the stop's arrivals.
  - Freight only, since riders plan trips on a line's times. On a back-and-forth line only the loading end waits.
  - Rating. A parked vehicle lets the stop's wait clock run, one step per day length step (7.8 peep hours at 76, 6
    minutes at 1), and full marks last 3 steps. So the trigger also fires on that clock, before it costs rating, load
    or not.
  - One load sends one vehicle. A load a vehicle on its way already counts on sends no second.
  - On a shared stop another company can take the load first. The vehicle then waits on its full load, as today.
  - A save bump for the new mode.
- Determinism holds: the trigger reads saved station cargo in `OnTick_Lines`.
- The user plans a grocery truck on a round through several towns (2026-11-13), and doubts parking fits it. Agreed
  (user, 2026-11-13): drop C. A round runs on times, and timed lines already park a truck in the depot between
  departures. A truck on a timed line loads what is there and leaves on time, with full load off.
- Agreed (user, 2026-11-13): a problem row in the line window for a stop where trucks wait long on a full load,
  "Prados keeps trucks waiting 10 h, 2 departures a day fit its milk", with a fix that sets those times. Built, see
  Supply row below.

## How much to show

- The vehicle status bar fits about 35 to 40 characters at the default width. Held cargo already dropped its amount so
  the taker's name fits ([loading-status.md](../ui/loading-status.md)). "Loading milk, full in about 10 h, Prados de
  Villanueva del Toro makes 290 litres an hour" does not.
- Agreed (user, 2026-11-13): one cause per place, no industry names in the bar. The bar keeps the fill time, "Loading
  milk, full in about 10 h", and its tooltip gives the producer's rate with names, "Prados de Villanueva del Toro makes
  290 litres an hour. This truck holds 3,000." "Waiting for dairy, no milk delivered" fits the bar. The industry window
  gives the rate and the ready figure.

## Built (2026-11-13, jgrpp 798b54e754 997716c25c)

- The store keeps today's and yesterday's output, so a farm with no stop holds 1 to 2 peep days. Since
  [linked production](linked-production.md) (2026-11-17) it keeps the store whole up to 2 days of the crew's pace,
  then the producer stands idle. It pours in the first
  hour a stop takes the cargo, in hour-sized pieces that split between stops and planned routes like hourly output,
  and stays out of the stops' fill rate. Code in
  [peeps-industry.md](../peeps-industry.md), save in [peeps-save.md](../peeps-save.md).
- The ready figure ends the production line, "2,800 litres of milk a day (0% transported), 4,700 ready", or "none
  ready". It counts the store, then the industry's own cargo waiting at its stops.
- The bar and its tooltip are in [loading-status.md](../ui/loading-status.md). Two changes from the agreed text,
  accepted (user, 2026-11-13): the tooltip gives the day figure the industry window shows, "Granja lechera de Cudinghattan makes 4,900 litres of milk a
  day.", since an hour of milk rounds to 100 litre steps. It says "Room left aboard: 4,300 litres of milk." in place of
  what the truck holds, since the room is what the wait fills.
- Tested on the standing save at day length 76. A farm with no stop held 4,700 litres at 2,800 a day. A farm's 8,400
  litre store went to its new plane stop. A dairy plane at a dairy with no milk read "Waiting for dairy, no milk
  delivered", and after a load of soybeans ran out, "no soybeans delivered". The stores matched across a save and load.

## Supply and piling rows (built 2026-11-14, jgrpp 704b657147)

- Code and figures in [line-supply.md](../line-supply.md). The supply row reads "Prados de Cudinghattan keeps aircraft
  waiting 28 h, 1 departure a day fits its milk", and its fix types those times and turns full load off.
- Agreed (user, 2026-11-14): a piling row for an end where cargo piles up because too few departures leave, "Prados de
  Cudinghattan has 15,400 litres of milk waiting, 29 departures a day fit it". Its fix types those times, or on a Fleet
  line buys a vehicle.
- Tested on the standing save at day length 76, with a milk plane from farm 535 to dairy 649 waiting for a full load at
  the farm. The supply row's fix typed 06:00 at the farm and 07:20 at the dairy, the leg and turnaround later, kept the
  measured legs, and a month later every departure was covered. 600 litres poured at the dairy named it: "3
  departures a day fit the milk at Central lechera de Sontown". A per-cargo full load lost only the milk's full load.
- A 15,000 litre pour at the farm showed the piling row, with Buy aircraft on a Fleet line and Set times on a Times
  line. Set times typed the 29 times the row named, and the next day the row gave way to the rows for departures with
  no vehicle.
- On a loop from the farm through the dairy and farm 481, run both ways by 2 planes, the row named the way,
  "Anticlockwise via Central lechera de Sontown keeps aircraft waiting 19 h, 1 departure a day fits its milk", as the
  strip's late rows do. Set times typed 06:00 one way and 18:00 the other, and a month later every departure was
  covered, each plane in its hangar between departures.
- The fix has no undo, and it replaces the line's typed times.
