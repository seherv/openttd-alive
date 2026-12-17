# Moving house

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

People change homes, after losing one or by choice, and housing pressure grows sleeper towns. All three
directions agreed (user, 2026-11-19), changed after a technical and a conceptual check. Design holds the rules to
build.

## Ask (user, 2026-11-19)

- "possibly one of our last features of the entire game, people moving to other houses". It came up over the driver
  rule in [../peeps-drivers.md](../peeps-drivers.md): a driver whose home goes while driving keeps the job until off
  the vehicle, then leaves the map. With moving, that driver moves instead.
- features.html row "Moving house" (later): "Peeps change homes, and housing pressure grows sleeper towns", from the
  accepted ideas in [town-needs-vehicle-wear-and-fuel.md](town-needs-vehicle-wear-and-fuel.md).
  [decided.md](decided.md) already says unhappy peeps move away and homes change by moving.

## Today

- A peep keeps its home for life. A new home fills with new peeps (`MoveIn`), and a removed home's residents leave the
  map, with two exceptions that rehouse them in their own town with their jobs kept:
  - a home a company clears: container homes at the town edge, gone after 30 peep days
    ([local-authority.md](local-authority.md) Displaced residents);
  - a corridor house: its people move into the town's new homes, then it is cleared ([city-transit.md](city-transit.md)).
- Town clearings that send people off the map: renewal, a store or office over homes, walk passages, promenades, and
  shedding for unmet needs or power.
- The rehousing chain already moves peeps between homes of one town: a new home fills from containers, then corridor
  houses (`RefillHome`, `RehouseFromContainers`, `RehouseFromCorridor`, `LinkIntoHome`). Moving extends that chain, so
  it fits the architecture.
- Satellites: a town past 2,000, or a city past 1,000, sends 1 in 4 growth steps to a satellite, houses of its own that prefer stations on
  lines out of town ([town-sprawl.md](town-sprawl.md)).

## Attack

1. Living closer to work is the commonest real reason to move, and it fights the decision that jobs never grow a town
   ([job-scale.md](job-scale.md) Round 6): a worker who moves next to the mine stops riding to it. So no move goes
   toward a job, a school or a university. Every move keeps the job and goes only where the job stays reachable, by a
   walk or planned rides both ways, so a mover becomes a rider.
2. A healthy town has no empty places, so every move needs a new home somewhere, and a move is growth put in another
   spot. A move inside one town changes neither the map nor the riders, so only moves between towns matter, and moves
   inside a town matter only where a home goes.
3. Few people lose homes today: about 50 renewals a year on a 512 map ([peeps-from-houses.md](peeps-from-houses.md)),
   20 homes shed in 6 months on the AI save with nothing forced. Moves on home loss alone will hardly show, the
   driver rule aside.
4. Moving must not make people. A sleeper town grows on its city's own growth, so the map grows as fast as before, in
   other places.
5. Simpler alternative for sleeper towns: send a city's growth to a linked town as newcomers who look for work in the
   city first, with no moves. I do not pick it, since city jobs are mostly held, so newcomers find few openings there
   and work locally or not at all. A mover brings a job it already holds, so each one is a sure commuter.
6. Back and forth. Movers can push a town's needs met under 50%, and then it sheds homes and its people move on
   again. So a town takes movers only with needs met from 75% and its growth not held, and movers never pick the
   town they left.
7. Satellites stay beside sleeper towns. A satellite is the city's own houses at a line's end. A sleeper town is
   another town, with its own name, council and rating.

## Directions

As first shaped. Design below holds the rules as agreed.

### A, lost homes only

A home the town wants for something else (renewal, a store, an office, a walk passage, a promenade) is marked moving
out. Its people keep their jobs and wait in it until new homes in their town, or in a town their jobs are reachable
from, take them. Then it comes down and the new building goes up. A driver who loses its home keeps its job. Nothing
new shows on the map, and the town window gets one line, "19 moving out". It costs little, since every town
clearing then works as a corridor house does today. Stores and offices go up a few peep days later than today.

```
Bigcity renews a block, or builds offices on it
 [H][H][M][H]     M = home moving out: its 19 people keep
       |              their jobs and wait in it
       v
 [H][H][+][H]     + = a new home in Bigcity, or in a town
                      their jobs are reachable from
then M comes down and the offices go up
```

### B, leavers move instead (A and B)

A town shedding for unmet needs or power marks its least happy home moving out, as it picks one today. Its people go
to the best town in reach: needs met from 75%, growth not held, the most of their jobs reachable. That town builds a
home for them faster, as it does for containers. Workers who reach their job from there keep it and ride back, the
rest look for work again. With no town in reach, they leave the map as today. Neglect a town and its people move to
the neighbour you serve. It costs little on top of A.

```
Greyford, needs met 40%           Brightvale, needs met 90%
 [H][M][H] ------ bus ------      [H][H][+]
     M: 19 people move out            + = home built for them
 Workers who reach their job from Brightvale keep it and ride back.
 Greyford window: "Moving away to Brightvale: 19"
```

### C, sleeper towns (A, B and C)

A big town under housing pressure sends some of its growth to a sleeper town: a town in reach with planned rides
both ways to it. The sleeper builds the home, and the city's workers whose jobs it reaches move in, keeping their
jobs. The places they leave in the city refill with newcomers when it next grows. Lines out of big cities grow
commuter towns, and every mover rides in. It costs more, since it needs a sleeper search and a move queue across
towns.

```
Bigcity 12,000              Elmstead 800
 [H][H][H] ===== rail ===== [H][H][+][+]
 housing pressure            new streets, filled by Bigcity
                             workers who keep their jobs
 their Bigcity places refill with newcomers
 Elmstead window: "Sleeper town of Bigcity: 140 ride there to work"
```

## My pick

C, built in the order A, B, C, since each step uses the one before. Only C runs in a healthy game and gives the
player more riders, and it is what the features row names.

## Agreed (user, 2026-11-19)

- All three moves, built in the order A, B, C.
- Housing pressure for C: a city growth step that finds no free plot goes to a sleeper town, and from 5,000 residents
  1 growth step in 8 goes to one as well. Round 1 sent every held step, changed after the checks.
- Sleeper town reach: no tile limit, only ride time ("it's completely influenced by our efficiency and that's fun").
  The checks set it at 45 minutes door to door. A sleeper town has at most half the city's residents, so two cities
  never trade growth.
- What the player sees, B. The town window's growth cause row names the move ("Building in Elmstead too, no free
  plots here", "Sleeper town of Bigcity, 140 ride there to work", "19 moving to Brightvale"), and the Needs window
  gets a Moves row ("Moved in: 140 from Bigcity  Moved out: 19 to Brightvale"). Two Town people news items, each at
  most once per town in 30 peep days like the others: "People are leaving Greyford for Brightvale" when B starts, and
  "Elmstead grows as a sleeper town of Bigcity" the first time C sends it growth. The leaving item is a warning the
  player can act on, and the sleeper item shows what a line brought. Town clearings get rows only.
- After the checks: people who lose a home wait in container homes, a move into a sleeper town is a swap, and moves
  toward work are dropped. Round 1 agreed them for workers riding over an hour, at 1 in 50 a year, but with the
  swap they barely show (about 2% of long riders a year) and they cost the most code.
- Some people still leave the map ("let's allow some vanishings"). Shedding is how neglect costs a town, and with no
  healthy town in reach the people have nowhere on the map to go.

## Design

The rules as agreed, for the build. Checks below says why each one is there.

### A, a town clears homes

- A town that removes a home with people in it for anything but renewal (a store, an office, a clinic, a walk
  passage, a promenade) sends them to container homes at its own edge, as a company clearing does, with no company
  charged. The new building goes up at once.
- They keep their jobs and move into the town's next new homes with the containers' speedup. After 30 peep days
  without one they leave the map. A driver whose home goes keeps its job the same way.
- Renewal keeps today's rule. Its people leave the map and newcomers fill the new home on the plot.

### B, a failing town loses people to a served neighbour

- A town that sheds a home (under 50% needs met, or short of power) sends its people to a container camp in the best
  town in reach instead of off the map. A town in reach is under 45 minutes door to door from the town left, has
  needs met from 75% and its growth not held, and is never a town those people left before. The best has the most of
  their jobs within 45 minutes, then the shortest time, then the lower town ID.
- With no town in reach they leave the map as today. Shedding still stops at the founding size
  ([needs-loop-leaving-homes-and-shortage-news.md](needs-loop-leaving-homes-and-shortage-news.md)).
- The home empties at once, so the town left recovers as it does today.
- Workers keep their jobs. One that cannot reach its job quits after 5 skipped days as today, and a driver living past
  48 tiles from its base already counts as unable to reach it (`DriverCannotReach`).

### C, sleeper towns

- A city growth step goes to a sleeper town when the city finds no free plot (`GrowTown` fails), and from 5,000
  residents 1 step in 8 goes there even with room. One draw per step: 2 in 8 to a satellite as today, 1 in 8 to a
  sleeper, the rest at home. Holds for needs, food, power or full building sites stay holds.
- A sleeper is another town with at most half the city's residents, needs met from 75% and growth not held, whose
  stations reach city jobs within 45 minutes door to door. The rank is the most city jobs within 45 minutes, then the
  lower town ID. Several cities can share one sleeper.
- The sleeper grows one step for the city. A sent step waits the full growth time, as a step that built does. If the
  sleeper builds nothing, the city's step fails and retries as today.
- A home built from a sent step remembers its city until it fills. When it fills, each working-age place goes to a
  city worker who is at home with no van booked, whose job is in the city, needs a ride from the sleeper and lies
  within 45 minutes. At the same moment a newcomer drawn as working age takes the mover's old place in the city (the
  swap). The other places fill with newcomers.
- The first movers wait a few peep hours for their routes, well under the 5 skipped days that quit a job.

### Every move

- A mover keeps its job, age, habit and appetite. Its family town becomes the town it left, so it visits back, and it
  carries a moved mark. The Moves row counts marked peeps by family town and home town.
- Door to door counts the walks, the mean wait (half the time between departures) and the time aboard. It is worked
  out when a move needs it, from the link graph's saved travel times, never from a cache a joining client builds
  differently.
- Mean wait (default): 10 minutes, counted once a trip, since the link graph keeps no departure times. A walk counts
  74 ticks a tile along the axes, from the home to the sign of a station whose walk zone reaches it and from a
  station's sign to the far end.
- Draws come from `PeepWorld::random` over lists sorted by index.
- Saved: the moved mark on each peep and each sent-step home's city, at the next free `XSLFI_PEEPS` version, claimed
  in [../peeps-save.md](../peeps-save.md) Version claims before use.

## Keeping the code small

The user asked that the code not grow too complicated. Two mechanisms carry every move. Lost homes (A, B) reuse the
containers whole, with only the town the camp goes up in chosen anew. Moves into a sleeper town are one swap inside the
home fill. The new parts are the door-to-door time search, the sleeper rank, the sent-step home's city and the moved
mark.

## Build plan

1. A and B: town clearings and shedding send people to container camps, the door-to-door time search, the moved
   mark and its save version, B's row and news.
2. C: the sleeper rank, the growth step hook, the swap in the home fill, the sent-step home's city, C's rows and news,
   the Needs window Moves row.

Each step runs a 16-month sync test, since both change the save. Step 1 also tests a held town clearing homes for a
clinic, which must go up at once. One screenshot goes to the user per step: a B camp, then a sleeper town.

Step 1 merged in peeps 2026-11-19: A and B, the door-to-door search (`peep_moving.cpp`), the moved mark at v103, B's
row and news. A 40-month sync test with ten towns shedding and the reach at 240 minutes moved 351 people, the same on
server and client.

- B measures from the centre of the town left to the centre of each candidate town, once per town step, and each
  mover's job from the candidate's centre, since the camp's tile is found only once the town is picked. A town sheds
  its least happy homes first. Their residents skipped or failed the most trips, often for want of a stop near, so
  measuring from the home moved almost nobody.
- A shedding town's container homes still empty first and their people leave the map. They had no home there, and
  some vanishings are allowed.
- A mover out on a walk or a van round when its home is shed finishes its trip at the camp, so its walker jumps to the
  other town on arrival.
- A mover remembers one town left, its family town, so a third move may go back to the town it left first.
- A trip counts only with a ride in it. A walk of up to 10 tiles also reaches a town, but a walk through a shared
  station does not.
- Measured on the standing save (2020, 2,942 ride commutes against 59,601 walked), centre to centre: 16 of 91 towns
  have a ride out of their centre, 10 reach another town, the closest pair in 72 minutes. No town moves anyone at 45.
  With short walks at both ends and the 10-minute wait, 45 minutes leaves about 25 aboard: some 30 tiles by bus or
  70 by train at the stop to stop paces in [longer-peep-day.md](longer-peep-day.md).
- `peeps_containers reach <minutes>` widens the reach for a test, unsaved and set on every side. At 240 minutes the
  standing save moves people from month 2 (docs/test-commands.md).

Step 2 merged in peeps 2026-11-19: C, sleeper towns, with its rows and news, and the sent homes saved at v106. A
16-month sync test on the standing save, with every town's growth holds turned off and the reach at 240 minutes,
sent 5 steps and moved 22 workers, the same on server and client. With the reach at 45, where no sleeper is in
reach, towns built 1,455 houses in 15 months against 1,520 before step 2, within noise.

- The draw for a sleeper is bits 13 to 15 of the satellite draw, a slice the satellite odds never reach, so the
  satellite odds stay as they were. Only a town's own growth step sends; founding, funding and the planned fill grow
  at home.
- The sleeper grows from its own centre, never from one of its satellites. A step that starts a building there waits
  the full growth time and a road alone half, as at home. Only a step that starts a home counts and posts the news.
- A big town's home try misses at random most of the time and waits the usual retry time, as before step 2. Each town
  saves its home tries in a row that found no plot. A home try that builds on a free plot clears the count. A garden
  filled on the 1 in 32 retry counts as a miss, since a town with only gardens left has no free plot either. From 70
  misses (`SLEEPER_NO_PLOT_MISSES`) the step finds no free plot, and every failed home try grows a sleeper town
  instead, until a home try builds again. 70 lies above the 99.5th percentile of the miss runs that ended in a home:
  67 of 1,738 runs in 16 months with every hold lifted, the longest 173.
- Only a step's first try, the one after a try that built, draws the 1 in 8, so it counts steps, not tries. A
  sleeper that builds nothing leaves that try at home, so a city with no sleeper in reach grows as before.
- Growth not held also means the town's own growth is on, so a town a game script or setting stops takes no movers
  and no sent step.
- The rank counts the city's workers by job tile, from homes a mover may leave, with the job in the town it counts for
  in the town window (`PeepJobTown`). It measures from the candidate's centre, as B does, and skips towns over half
  the city's size before any ride search.
- Movers are measured from the sleeper's centre too, never from the new home, which stands only once the town is
  picked. Drivers stay, since their depot sets their home, and a mover never goes back to a sleeper it left.
- A multi-tile house fills its north tile through the swap, and its other tiles with newcomers.
- The rows and the Moves row read only the moved marks. A B move into a town at most half the size reads as a sleeper
  move, since nothing saved tells them apart.

## Checks (2026-11-19)

A technical check (code paths) and a conceptual check (play) of the round 1 and 2 design, asked by the user ("this
sounds like it could mess things up if done wrongly"). Their faults and the rules in Design that answer them:

- Moving single people. Homes fill and empty whole. Only `EmptyHome` and `RefillHome` change a town's population, and
  a load refills any part-full home with new draws, so a part-full home left by a move desyncs a joining client
  (`peep.cpp` load loop). Moving one worker also cost the town left a whole growth step to refill one place, while
  the job town built a whole home and filled the rest with newcomers. That shifted about 18 people of growth per
  move toward the job town, the outcome job-scale Round 4 rejected, and left sleeper towns with working adults only,
  since ages never change. Answered by the swap.
- Waiting in a marked home. Under A a held town stopped for good: a clinic over homes waited for rehousing, rehousing
  waited for growth, and growth waited for the clinic. Under B the town left never recovered, since its marked
  residents kept missing rides while the shedding pace marked more homes. A waiting store needed a saved pending
  build, and a peep out on a trip could not change home. Answered by the containers.
- A held city drained into its sleepers. Out of food, power or materials, every step went out while the refills of
  its emptied places waited for the same food and power, and a player could farm that by holding back materials.
  Answered by sending only steps with no free plot, plus 1 in 8.
- Retries multiplied growth. A held or failed step retries within about 69 ticks (`TownTickHandler`), so a sleeper fed
  on retries grew many times over. Answered by the full wait after a sent step.
- No route, no reach. Planned routes exist only for station pairs that already have demand (`peep_demand.cpp`), so a
  town with no movers had no route to the city and C never started. Answered by the door-to-door time from the link
  graph. Today's `RideTicks` counts time aboard only.
- Moves to a job within walking distance ended a ride instead of making one. Answered by taking only workers whose
  job needs a ride from the sleeper.
- Sound as designed: movers keep job, age and habit, and visit the town they left. No move goes toward a job, school
  or university. Taking movers from 75% and shedding under 50% leaves a band that damps swings. The half-the-city cap
  stops two cities trading growth. Reach by ride time rewards fast lines. Hamlets at stations make natural sleepers,
  and satellites stay apart. The two news items fit the news rules.
