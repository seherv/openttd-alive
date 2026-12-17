# Council, the first wishes (build spec, 2026-11-16)

Current rules: [Council](../systems/council.md). This page records how they were decided.

The five items the user picked first ([council-wishes.md](council-wishes.md)): a train to a named city, shorter
waits, a stop in a quarter, workers to an industry, and the rule trucks off the old centre. Their window is on
[../ui/council-window.md](../ui/council-window.md). Every number here is my default (2026-11-16), to tune by playing.

## Facts the numbers rest on (read 2026-11-16)

- A calendar month at day length 76 is about 3.9 peep days (a peep day is 43,200 ticks). A bus on the standing save
  earns about €3,800 a month in fares (longer-peep-day.md).
- A town has no money field. `TownMood` holds wanted and met rides per kind, and `PeepWorld::misses` holds missed
  rides by home town, ride kind, cause and named town, fading by 724/1024 a peep day. A miss names nothing finer than
  a town.
- `WalkStationsReaching(tile)` lists the stations whose walk zone reaches a tile, uncached.
- `PeepIndustryShortage` gives an industry's cause: None, NoStation, NoLine or FewWorkers. A crew counts `jobs`,
  today's `shifts` and `local_shifts`.
- A road vehicle's front enters a new tile at one place (`roadveh_cmd.cpp`, where `OnRoadLightEntered` is called).
  `RoadVehicle::IsBus()` tells a bus.
- Nothing marks a town's core but `Town::xy`. `_town_zones` (chunk `GRNS`) holds the saved quarter zones.
- `ExpensesType` has no row of ours. Vanilla subsidies pay as a multiplier on the fare.
- `ViewportDrawCorridors` outlines a tile set with dashed lines, and the plan lines draw a dashed line between two
  tiles. No general outline helper and no hover hook exist.

## The council

- Every town from 300 residents has one. It holds at most 1 item under 500 residents, 2 under 2,000, 3 under 5,000
  and 4 above.
- It reviews once a calendar month, in the town's monthly loop: budget, each item's figure, pay and fees, items that
  end, then at most one new item, so news stays calm.
- Budget a month: residents times €3, times the character (trade 1.5, resort 1.2, port 1, works 1, university 0.7,
  country 0.6), times 60% to 100% by the share of the town's wanted rides that were met. Money follows inflation as
  running costs do.
- Each kind takes a fixed share of the budget, its allotment: train 30%, waits 25%, workers 20%, trucks 15%, stop
  10%. The five sum to 100%, so a council never overspends, and what no company earns is not carried over.
- The allotment is the item's Worth in the Councils list. An item paid per rider divides it by the riders the
  council wanted when it raised the item, which gives the rate shown ("€1.20 a rider"). The rate is at most €8 a
  rider, a cap that follows inflation, and such an item's Worth is then the rate times the wanted riders (user,
  2026-11-17).
- Pay and fees are summed per company over the month and booked at the review, as a new finance row "Council
  payments" among the revenue rows.
- Urgency picks the next item: the kind's score from 0 to 1 (below) times the character's weight. An item is raised
  from 0.25.

| | train | waits | stop | workers | trucks |
|---|---|---|---|---|---|
| trade | 2 | 1.5 | 1 | 0.5 | 1.5 |
| port | 1 | 1 | 1 | 1.5 | never |
| works | 0.5 | 1 | 1 | 2 | 0.5 |
| resort | 1.5 | 1 | 1 | 0.5 | 2 |
| country | 1 | 0.5 | 0.5 | 1 | never |
| university | 1.5 | 2 | 1.5 | 0.5 | 1 |

## A train to a named city

- Raised by a town from 500 residents, for the town of at least 1,500 residents and at least 24 tiles away that its
  `NoRoute` misses name most, every ride kind summed. Score: those missed rides a peep day over 2% of the residents.
- Wanted riders: the missed rides a peep day when raised or 2% of the residents, whichever is more, times the
  month's peep days, at least 50 (user, 2026-11-17).
- A rider counts when a peep leaves a train at a station of one of the two towns, having boarded it at a station of
  the other. Either direction, any peep, whichever company runs the train.
- Pays the rate per rider. Past the wanted riders the Worth is split by each company's riders.
- Now: "no line", else "210 of 400 riders". Met from half the wanted riders in a month.
- Ends 12 months after the first met month. Withdrawn after 6 unmet months with a score under 0.1, which a coach
  link brings about.
- On the map: a dashed line between the two town centres.

## Shorter waits

- Reads the wait the character step counts at boarding, over every company's boardings in the town.
- Raised when the town's typical wait is over 1.25 times its patience, with at least 30 boardings a peep day. Score:
  the wait over the patience, less 1, over 3.
- Pays each company the allotment times its share of the town's boardings that month, in full while that company's
  own wait is inside the patience, falling in a straight line to nothing at twice the patience. So a company earns
  its part whatever the rival does.
- Now: the town's wait beside the patience, "34 min of 20". Met when the town's wait is inside the patience.
- Never ends once raised, as a town that buys its public transport keeps paying. No fee.
- Nothing on the map.

## A stop in a quarter

- Quarters have no names yet. The town is cut into cells of 8 by 8 tiles from its centre. The target is the cell
  with the most residents in homes no bus, tram or train stop reaches on foot (`WalkStationsReaching`), from 60
  residents or 5% of the town, and never a cell already met. Score: those residents over 10% of the town. Counted for one town at its review.
- Named by its side of town: "A stop in the north-east", or "in the centre" within 6 tiles.
- Met when 70% of the cell's residents are reached by a stop that had a boarding in the month. Now: "no stop",
  "stop, no riders" or "met".
- Pays the allotment a month, split by boardings at the stops that reach the cell.
- Ends 12 months after the first met month.
- On the map: the cell's dashed outline.

## Workers to an industry

- Raised by the industry's town (`Industry::town`) for an industry whose shortage reads NoStation or NoLine with at
  least 10 open jobs. Score: open jobs over 5% of the town's residents. FewWorkers is no transport fault and raises
  nothing.
- Wanted riders: the open jobs when raised, times the month's peep days.
- A rider counts when a peep on a work ride to that industry arrives by vehicle, for the company of the vehicle it
  leaves last.
- Pays the rate per rider, split past the wanted riders as the train item is.
- Now: today's filled shifts of the jobs, "12 of 140 jobs". Met when the shortage no longer reads NoStation or
  NoLine and riders came in the month.
- Ends 12 months after the first met month, or when the industry closes.
- On the map: a ring round the industry.

## Trucks off the old centre

- The old centre is a saved zone, a new `TownZoneKind`: the square of 7 by 7 tiles round `Town::xy` for a town from
  1,000 residents, 9 by 9 from 5,000. Given at generation, or at the review when a town first passes 1,000, and never
  moved or resized. It changes nothing about growth or house picks until its art comes.
- A truck is a road vehicle with a freight load. Buses, every tram (a freight tram too) and the company vans the
  game drives do not count, so a freight tram is one answer to the rule.
- Counted when a truck's front enters the zone from outside, per company, at the tile entry event. A bit per map
  tile, rebuilt from the saved zones on load, keeps the test to one lookup. Counted in every town with an old centre,
  since the figure also raises the item.
- Limit: 8 trucks a peep day plus 2 per 1,000 residents, set when raised. That leaves room for the stores'
  deliveries.
- Raised by a town from 2,000 residents. Score: the town's trucks a day over the limit, so it is raised from a
  quarter of the limit.
- Kept (at or under the limit) pays the allotment, split between the companies that delivered freight to the town's
  stations that month by their share of it. No freight delivered, nobody is paid.
- Broken: each truck over the limit costs the allotment over a month of trucks at the limit, about €37 in a town of
  3,000, charged to each company by its share of the trucks. At twice the limit the fees equal the allotment.
- Now: "31 a day of 20". Met while kept. A rule never ends.
- On the map: the old centre's dashed outline, on hover as the others, and while a road vehicle's orders or a road
  build tool are open in that town.
  - While the town holds the rule, each road entering the old centre from outside carries the Vienna Convention C,3e
    no goods vehicles sign: a white disc in a red ring with a black lorry, on a grey post, no plate. It stands on the
    zone's edge tile, on the right-hand kerb of a vehicle driving in, at the tile's outer edge and a unit further into
    the road than that kerb's light post, so it never stands on a light post, street lamp or zebra sign. Its face
    shows to the camera, one sprite per axis, as the zebra sign does.
  - A diagonal road entering the old centre carries it too: on the right-hand kerb of a vehicle driving in, from the
    edge's corner on that side, where the kerb crosses the edge, on the kerb line a unit in from the piece's lamps.
    A crosswalk's bars, its own or those spilled from the tile across the arm, a street lamp or a light post move it
    on along the kerb; the arm's X or Y face stays. A piece whose only kerb there is its cut corner stands it on the
    corner when no bar covers it. On a straight bent into a piece, the walk stops 2 units in, before the asphalt.
  - An entry is a road vehicle's way in by trackdir, so no sign on a cobbled tile's arm whose outside neighbour is a
    level crossing, road depot, bridge ramp or tunnel portal, on a stub no road outside meets, on a tram-only road, or
    where the edge tile's road or the road outside runs one way out of the old centre. A low bridge hides it, as it
    hides street lights. Road works on the edge tile hide it as they hide lamps; works outside leave it standing.
  - A drive-through stop on the edge tile carries none, since its shelters fill both kerbs.
  - At a junction with traffic lights the light posts take the kerb corners, so the sign hangs on the entry arm's light
    post under its head, facing the camera like the standing sign (user, 2026-11-19, over no sign there and a sign
    past the post). An arm whose post stands on the tile it holds on hangs the plate on that post.
    `OldCentreTruckSignArms` picks the arms for both. The plate shows only on an arm vehicles drive
    in by, since only that post has a vehicle head. It draws in a sprite combine with its post, so it never sorts
    behind the post at any zoom. It touches the pole on the side away from the walk head and never covers a lamp or
    the walk head.
  - Drawn only (`DrawOldCentreTruckSigns`, jgrpp/src/road_light.cpp). `RebuildCouncilTownKinds` redraws the old
    centre of a town that took up or lost the rule, so the signs come and go at once.
  - Art: `tools/roadset/truck_sign.py` sketches the sign, has Seedream redraw it and cuts the pick at 1x, 2x and 4x
    into `art/truck_sign/`. It shares the sketch and cut code with `zebra_sign.py` through `sign_art.py`. The 2
    sprites ship at the end of cobbles.grf (`SPR_COBBLES_TRUCK_SIGN_X`), since they are the old centre's own art
    and road_lights.grf belongs to the junctions. 6 Seedream pulls cost 0.108 USD, pull 4 picked. Pull 5 drew both
    discs face on, unslanted, and read better at 2x.
  - `truck_sign.py plate` cuts the same pick, disc only, into `art/truck_sign/plate*` (`SPR_COBBLES_TRUCK_PLATE_X`),
    `PLATE_WIDTH` 5 normal px wide, cut right of the pole with its top 7 px above the foot, where the vehicle head
    ends. Where the walk head is on the right, `TruckPlateOffset` moves it left by its width plus the pole, 6 px. A
    screen move is a whole world offset ({2, -1, 1}) only when even, so `PLATE_WIDTH` stays odd.

## What goes

- The 8 town actions: their command, cost and procs, the action list and Do it button, and the script calls. The
  saved fields they set stay with their readers, so old test saves load.
- Vanilla subsidies: nothing creates one, and the Subsidies window, its toolbar entry and its news go, replaced by
  the Councils list. The pool and its save code stay for old test saves.
- The news kind "Subsidies" becomes "Councils": a line when a council raises an item, and one when a company first
  meets it.

## Build order

- Step 1, no windows: the items saved in `PEEP` under a new `XSLFI_PEEPS` version, the budget and the monthly review,
  the old centre zone, the five kinds raised, counted and paid, the finance row, the news, and a test command
  `peeps_council` that lists a town's items and forces a review. Checked on the standing save by the console.
- Step 2: the council window, the Councils list, the hover outline, and everything under What goes. Checked by
  screenshots.

## Built

- Step 1, 2026-11-17, merged at f1b8a9398f: `src/peeps/peep_council.{h,cpp}`, code rules on [../peeps-council.md](../peeps-council.md),
  saved in `PEEP` from `XSLFI_PEEPS` v84 with the 16th expenses row "Council Payments".
- Step 2, 2026-11-17: the council window, the Councils list and the map outlines, laid out on
  [../ui/council-window.md](../ui/council-window.md) Built. The town actions, vanilla subsidies and their window,
  toolbar entry, news and script calls are gone, the news kind reads "Councils", and `peeps_statue` went with the
  statue action. Script events for subsidies stay declared and are never raised, so old scripts still load.
- Step 3, 2026-11-17: the €8 cap on a rider's rate, the train item's wanted riders from 2% of the residents, and an
  item's Now filled when it is raised. Items saved before keep their wanted riders.
- Choices the spec left open:
  - A train rider counts when the trip runs between the item's two towns, each end judged by the towns whose homes or
    centre its station's walk zone reaches, whatever town the station is filed under (user, 2026-11-17). A cargo
    packet does not know where the peep boarded this train, so the start is the trip's first station. A rider who
    changes trains in the trip's end town counts once. One rider counts for both items of a town pair.
  - That trip's first station and the station the peep leaves the train at lie at least half as far apart
    (Manhattan) as the two town centres, so a ride inside one town to a stop that reaches a few homes of the next
    does not count (user, 2026-11-17).
  - A stop counts for a stop item when its walk zone reaches the item's cell, whatever town it is filed under (user,
    2026-11-17).
  - Freight for the trucks item counts for every town with a house in the delivering station's catchment, whatever
    town it is filed under (my default, 2026-11-17). A station with no house in its catchment counts for none. The
    walk zone cannot decide it, since a truck stop has none.
  - Trucks out of a tunnel or bridge into the old centre count as entries (user, 2026-11-17).
  - Trucks: mail and passengers are no freight, and freight shares compare raw cargo units. Company vans are skipped
    (`IsCompanyVan` in `OnPeepCouncilRoadEntered`).
  - A stop item pays only in a month it is met.
  - A stop or workers item ends after 12 unmet months in a row, so one no company can meet does not hold a slot
    forever (user, 2026-11-17). The spec ended them only 12 months after a met month.
  - A want a council gave up (a stop or workers item after 12 unmet months, a train item withdrawn) rests 12
    reviews in that town before it can be raised again: the same kind for the same named town, industry or cell
    (user, 2026-11-17). The town can raise the same kind for another subject at once. An item that ended after it
    was met does not rest. Rests go with the town's council, and a workers rest with its industry.
  - The met news waits for the first month a company earns from the item. For trucks it names the company that
    delivered the most freight.
  - A town that falls under 300 residents loses its council and its items.
  - An old save gets its old centres at each town's first review.
- Tuning, standing save, month 3: budget a month beside the fares companies earned there (each company's month of
  fares split by the town's share of its pickups).

| town | residents | budget | fares |
|---|---|---|---|
| Torremerluza | 22,237 | €46,030 | about €37,800 |
| Valdesalmones Viejo | 5,861 | €18,198 | about €15,600 |
| Cangrejal de Abajo | 1,364 | €4,542 | about €9,500 |

- So a big town's council can pay as much again as its fares, and a small town's half of them or less.
- With the cap, every train item on the standing save at month 2 pays €8 a rider, so its Worth sits under the
  allotment: Valdegraja (21,558 residents) wants 1,683 riders worth €13,464 of a €21,536 allotment, Toral (6,658)
  519 riders worth €4,152. The two workers items measured stay under it (Playa del Jabalí €4.39, Valdegarza €6.48).
