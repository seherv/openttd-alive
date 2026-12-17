# Roads and town streets: town streets and lanes

Walk zones are on [walk-zones.md](walk-zones.md).

- Town streets (agreed 2026-10-20, the rest picked 2026-10-22): main roads first, with no open stubs. Each town lays
  main roads toward its neighbours, along JGR's public roads where they exist, and a ring road at set sizes, in a faster
  road type. Big towns build their main roads as one-way pairs, two lanes each way, and keep local streets two-way
  (user, 2026-10-22, [avenues.md](avenues.md)). Local streets fill the blocks between and loop back to a main road. Cul-de-sacs stay few (user,
  2026-10-22: "it's fine to have some but don't go full american and make everything suburbs with cul-de-sacs, this is
  still an european styled game"): a street loops back to a road wherever it can, and ends in a short close lined with
  houses only where water, a slope, a railway or the map edge stops it, or now and then at the town's edge. A street
  that ends near another road joins it, and a stub with no houses gets houses at its end or is never laid. District
  pieces fill the blocks between main roads, such as a block, a high street or a square, picked by zone and slope as
  Simutrans's cityrules does, with growth tile by tile where no piece fits (user, 2026-10-22), built as quarters
  ([quarter-zones.md](quarter-zones.md), [quarter-tiles.md](quarter-tiles.md)). Hamlets become named districts of
  their town instead of new towns, named on the map and sharing its rating and mood (user, 2026-10-22), not built yet. A
  new town is its growth run fast (`DoCreateTown` runs 4 growth steps per starting house), so towns take this shape from
  map creation. Measure each step with `tools/townsets/sprawl.sh`. Districts also make up the 6.7% of residents that
  footpath plots take, by town spread or denser parts (user, 2026-10-26, [walk-passages.md](walk-passages.md)).
  - Slice 1 built 2026-10-22 (jgrpp d8cb750): no stubs, loops, closes and main roads in the town's own road type. Nothing is saved, so old saves grow the new way. Defaults picked, unless the user objects:
    - A street that cannot go on searches up to 6 tiles of open land for a road at least 8 road steps away along its own
      streets, and joins it. A street goes on only past a plot the town builds now, so the edge waits for plots instead
      of laying bare road. A side street branches only toward such a plot and lays its first tile with the junction.
      Plots beside a street's end are never gardens, so every end gets houses. A house never takes the tile a street end
      goes on into.
    - A street ends in a close only where water, a slope across its way or a steep one, a railway or the map's edge stops it, with a house beside. At the edge a street waits at its last plot, with houses, until the town grows. Streets no longer cross railways; main roads still do.
    - Neighbours form a relative neighbourhood graph: the up to 4 nearest towns within 128 tiles, each kept unless a
      third town lies nearer to both. Hamlets count. On 1 in 2 growth steps, on top of the step, a town lays one half
      tile of a main road toward a neighbour drawn at random, from the 3 road tiles of its network nearest that
      neighbour, until it reaches that neighbour's own roads. It follows public roads and other roads where they lead.
      It keeps its heading until the other way is twice as far, so it runs in long straights.
    - Grid layouts keep their grid: of these rules only the main roads and the houses at street ends apply to them.
  - Measured with `tools/townsets/sprawl.sh` (512 map, 89 towns, seed 42). Free dead ends are those no water, slope, railway or map edge stops:
    - Grown to four times their houses, same founded towns: free dead ends per town 15.3 to 7.3, with houses 71% to 88%,
      ends facing a house 4.4 to 0.5, ends in the dense core 3.1 to 1.4, stubs on junctions 2.8 to 1.2. Road per house
      1.61 to 1.47, a stop catches 139 to 144, land within 3 tiles of a house 59,712 to 59,426.
    - Better roads layout, own maps: free dead ends 12.7 to 7.4 (67% to 90% with houses), road per house 1.20 to 1.09, a stop catches 155 to 180. With public roads: 15.0 to 7.6 (73% to 90%).
    - At map creation towns hold 36% more people (28,384 to 38,610 residents), with road per house 1.27 to 1.82 and a
      stop catching 132 to 104, since main roads open frontage and fewer growth steps fail. The 1024 bench map holds a
      third more peeps and takes 4.3 s against 3.7 s (stock JGR 3.1 s). Open for the user: whether founding should lay
      fewer steps to keep the old sizes.
    - 20 years with every town's needs met, same founded towns: 1,581 new houses against 840, since streets stop laying
      bare road and more growth steps build homes. Free dead ends 7.5 to 6.1 (59% to 70% with houses, the rest mostly
      main road ends still reaching for a neighbour), road per house 1.55 to 1.71, a stop catches 117 to 107. Open for
      the user: whether to slow growth back to the old pace.
    - A main road step costs about 10 us, 128 us at most, over 1.9 million steps of towns grown to 16 times their houses.
    - Known: a town's growth walk ends when it steps on another town's road, so a main road that runs up to a neighbour's edge ends some of the neighbour's walks there.
    - Built 2026-11-11 (jgrpp f4f7d58b69): a growth walk that meets a street end it cannot extend, or a dead end, turns back
      and walks on, where it used to end there. Hemmed cities then stalled short of their target, since most walks
      from the centre ended at the same few ends near it ([quarter-zones.md](quarter-zones.md) Built). In play the
      same walks build more often, so towns with such ends grow nearer their set rate. Not measured in play.
- Towns (user, 2026-10-20): fewer, bigger and more complex, with small towns spread out more.
- Highways: motorways, their rules, look and slices are on [motorways.md](motorways.md).
- Lanes: a one-way road tile runs both its lanes one way, and JGR lets vehicles stay in the overtaking lane, so two one-way roads side by side make two lanes each way today. Bus lanes wait for private cars.
- Private cars: [private-cars.md](private-cars.md).

## Straight runs (user, 2026-11-17)

- Raised with faster vehicles ([longer-peep-day.md](longer-peep-day.md)): "we might need to make streets slightly longer
  on average and make blocks in towns stretch a bit more", since a vehicle at twice the pace with a soft speed-up needs
  room to reach its top speed.
- Attack:
  - A road vehicle keeps its speed straight through a junction. In a corner the realistic road model holds it to 7/8
    of its top speed, and the original model, which the user's games ran on 2026-10-29, keeps 77% of its speed
    ([curves-and-slopes.md](curves-and-slopes.md)). It stops at a lit junction, a zebra's walk turn, a stop or the
    vehicle ahead. So junctions slow a bus only where they carry lights or where its route turns.
  - Longer blocks leave back plots with no street. Those become backyards (quarter-tiles.md), so a block holds fewer
    homes and a town spreads wider for the same people.
  - On 2026-10-25 shorter blocks were wanted for walks round the block. The footpath passages built since
    ([walk-passages.md](walk-passages.md)) keep walks short through a longer block.
- Directions (`=` main road, `-` and `|` streets, `+` junction, `h` house, `.` backyard, `:` passage):

  ```
  Today (better roads)       A: longer blocks everywhere     B: main roads kept clear
  ==+=====+===+=====+==      ==+===========+=========        h h h h h h h h h h h
  h | h h | h | h h | h      h | h h h h h | h h h h         ==+===========+======
  --+-----+---+-----+--      h | h . . . h : h . . h         h | h h h h h | h h h
  h | h h | h | h h | h      h | h . . . h | h . . h         --+---+---+---+---+--
  h | h h | h | h h | h      h | h h h h h | h h h h         h | h | h | h | h | h
  --+-----+---+-----+--      --+-----------+---------        h | h | h | h | h | h
  ```

  - A: a side street branches at least about 6 tiles from the last. Parallel streets stand 4 or 5 tiles apart, with
    backyards on the back plots and a passage every few houses. Every street gets longer runs, at fewer homes a tile.
  - B: side streets join the main roads and ring roads at least about 6 tiles apart, with houses facing the main road
    between. Local streets stay as today. Lines on the main roads get long runs, and density stays.
  - C: change nothing until the soft speed-up is in, then measure how far buses run between turns, lights, zebras and
    stops on the standing save, and pick A or B by that.
- My pick: C first, then B. The speed build already reports how many tiles a bus needs from a stop to 50 km/h.
- The user, 2026-11-17: "okay we can start measuring first, but the thing about towns is that they're obviously very
  jagged and buses are braking all the time to take curves which is the real problem (not necessarily the block
  sizes but the length of uninterrupted roads)". C picked. The measure counts the straight runs of town roads and
  what slows buses, under both road models, on the `peeps` tip and again on the soft twice build. The directions
  for straighter roads come from its numbers.
- Measured (2026-11-17), `peeps_roadruns` (docs/test-commands.md) on the `peeps` tip:
  - A run is the tiles a vehicle drives straight, through junctions, up to a corner or a dead end. Shares are of
    road tiles. Main roads are the town main road type, rings included. A staircase is a corner with a corner the other
    way within 2 tiles.
  - The standing save (41 villages, 47 towns, 3 cities): 18450 town road tiles, 13.2 corners and 5.2 staircase corners
    per 100 tiles. Runs: median 6, p75 11, p90 18, and 13% of tiles lie in runs of 1-2, 30% in 3-5, 31% in 6-10 and
    26% in 11 or more.
  - Main roads (5662 tiles): 14.7 corners/100, 7.8 staircase, median 10, p90 36, half the tiles in runs of 11+.
    City main roads are the worst: 21.3 corners/100, 15.1 of them staircase. Streets (12657 tiles): 12.6
    corners/100, median 6, p90 12, 16% in 11+. Villages, towns and cities differ little apart from that.
  - A fresh map from `make_standing.sh`'s settings gives the same figures to the decimal (13.2 corners/100, median 6,
    p90 18), and a month of growth changes 1 tile. The jaggedness comes from generation, not from later growth.
  - Worst towns, corners/100: Cabo del Jabalí 19.5, Las Garzas 18.5, Valdegarza 16.7, Valdegraja (city) 15.8.
  - What makes the 1764 corners at a run of 2 or less, as the census classifies them:
    - Main road staircases, 25% (70% of the main road ones): rings and waterfront roads in `town_skeleton.cpp`
      pay `RING_COST` 5 or `WATERFRONT_COST` 8 a tile off their curve against `TURN_COST` 6 a turn, so a diagonal
      arc or bank comes out in one-tile treads.
    - Growth turns, about 40%: street staircases 29%, plus corners with a house (10%) or open land (2%) straight
      ahead. `GrowTownInTile` turns a new street tile a random way 1 time in 4.
    - Joins to a nearby road, 23%: the short arm ends at a junction (`TryJoinStreet`).
    - Water, rail and the map's edge 6%, loop backs 3%, slopes 2%, company roads 1%.
  - Buses over one month, sampled every 2 ticks (59 buses under the original model, 69 under the realistic one).
    The speed they could hold where they were averaged 65 km/h. Under the original model they kept 90.3% of it
    and ran under 95% of it for 29.1% of moving time: corner 5.7%, after a corner 6.0%, stops 6.4%, turning back
    4.3%, slope 2.5%, behind a vehicle 0.6%, other 3.6%. Under the realistic model they kept 94.8%, under 95% for
    22.4%: corner 8.7%, after a corner 5.9%, stops 3.4%, turning back 3.0%, slope 0.3%, other 1.1%. Corners and the
    speed-up after them are 40% of the time under speed under the original model and 65% under the realistic one.
  - The original model's run drove 88k bus tiles in the month, the realistic one's 256k, at the same 34 to 36 moving
    ticks a tile. Company vans built under the original model got no track speed cache, stood at speed 0 in their
    depots' exits and held the buses ([peeps-vans.md](../peeps-vans.md) The van). After the fix in jgrpp 3e9328a87d, a
    month on a save made under the original model drives 286k tiles, up from 98k. Buses drive 69% of their time (24%
    before), sit in depots 0.1% (43%), and 9 peeps end stranded (54). The realistic model's run is unchanged at 256k.
  - Buses turn 2.1 times every 10 tiles. Their runs: median 6, p75 11 to 13, p90 26 to 28, and 16 to 17% of tiles in
    runs of 1-2. Turning back on the road costs as much as stops under the realistic model.
  - Lights and zebras read 0%: no bus waited at one, since only companies build lights and the standing save's
    bus routes carry none.
  - Pictures shown to the user at normal zoom: Cantacigarras Mayor's main road snaking along the river in one-tile
    treads, the centres of Torremerluza and Casas de los Péscidos where buses turn most, and a 51-tile road between
    towns.
- Directions for straighter roads (2026-11-17), each a generation change with nothing saved, so old saves keep
  their roads:

  ```
  Main road along a bank today      In treads of 3 or more
  #                                 #
  ##                                #
   ##                               ###
    ##                                #
     ##                               #
      #                               ###
  ```

  - A: all three causes. Rings and waterfronts lay treads of 3 or more inside their band (a turn costs more than a
    tile off the curve). A growing street turns at random only after 4 straight tiles and never back the other way
    within 2, so streets bend but do not staircase. A join takes a road ahead over one beside, with at most one bend.
  - B: main roads only, the rings and waterfronts above. It takes 70% of the main road corners and a quarter of all
    short runs. Streets stay as today.
  - C: main roads and street staircases, joins left as they are, since the loops they make were wanted.
  - Each is measured by the census against today, plus each town's growth, since straightening the shape roads once
    cut a port city's growth by a third ([world-generation-for-reach.md](world-generation-for-reach.md) step 5).
  - My pick: A, one commit per cause, census and growth after each. The soft twice build's bus sampler shows what
    corners cost at the new pace.
- On hold for diagonal roads (user, 2026-11-17, direction B), which give generation diagonal pieces to lay in place of
  one-tile staircases and so change these directions: [diagonal-roads.md](diagonal-roads.md).
- Main roads done by diagonal roads step 6 part 1 (2026-11-22): generation lays them as straights and piece runs, so
  short-run corners on main roads fell by 71% on the ten ring seeds, and the staircases' share of them from 53-71% to
  21-54%. Street staircases, joins and houses ahead are left for growth, part 2, when these directions are picked
  again.
- Street staircases done by step 6 part 2 (2026-11-22): growth lays them as runs. On the ten seeds grown to twice
  their houses, the staircases' share of short-run street corners fell from 49% to 38%. Joins (32%) and houses
  ahead (18%) lead. The directions A to C wait to be picked again on these numbers.

## Checkpoint: roads and town streets

roads and town streets (user, 2026-10-19, DESIGN.md Roads and town streets). Agreed 2026-10-20: U-turns build first,
only where the player builds for it, every drive-through stop turning vehicles, then town streets by main roads first
with no open stubs. Lines fold into the timetables and routes item. Private cars come very eventually, public transport
staying the focus. Walkers on the map are already decided (DESIGN.md Decided, a drawing on each client, never synced).
Raised: walk zones, where railways, motorways and water cut a stop's walking reach and crossings join it, which would
also answer the walk item above. A drawn walker follows the zone's way to its stop, crossings included, and a walk lasts
the length of that way. Walks to work and the shops end at no stop, so they need the same cuts, likely a label per tile
for which side of them it lies on, whose upkeep as track gets built is to measure on a 1024 map. Picked 2026-10-22:
district pieces as the fill of the main roads' blocks, founding included, hamlets as named districts of their town, big
towns' main roads as one-way pairs, cul-de-sacs few since the game is European (DESIGN.md Town streets). Town streets
slice 1 built 2026-10-22 (jgrpp d8cb750, DESIGN.md Town streets): streets join a road nearby or wait for plots rather
than leave bare stubs, every street end gets houses, closes only where water, a slope, a railway or the map edge stops
them, and main roads to each neighbour in the town's own road type. Free dead ends halve and nine in ten have houses.
Open for the user: towns at map creation hold 36% more people, and unserved towns with needs met grow near twice as
fast. The faster road type, ring roads, one-way pairs, district pieces and hamlets as districts wait for the road type
talk. Walk zones wanted (2026-10-22). The walk graph (user, 2026-10-22): walkers cross open land anywhere, in towns walk
along the streets, and cross a street only at a crosswalk or zebra ("they MUST use them"). A house is only a walk's
start or end, a house with no street in front crossing its neighbours to one, and a road with grass verges is crossed
anywhere like open land (user, 2026-10-22). The game draws a road with pavement from its nearest town's rings, which
grow with the town, so hamlets and town edges count as country. No forced paving (user, 2026-10-22: players place
crossings where they want). More paved rings (user: "real country feel in cities is pretty hard to find") wait for the
town generation talk, which the user wants overhauled too. The reach (user, 2026-10-22, "fine for now"): 6 walked tiles
for bus and tram stops, 10 for train stations and airports, its demo on the map built 2026-10-22 (jgrpp 01a88d4,
`peeps_walkzone`) and approved (user: "walk zones looking good"). Motorways (user, 2026-10-22): shape A and the speed
ladder of 50, 80 and 130 km/h picked, look `green` picked with changes and redrawn (DESIGN.md Highways). Next: shape the
build, the motorway road type, how it is laid, ramps and the sprite cut. Lights built 2026-10-20 (jgrpp 950ae19) and
reworked the same day as the user asked (a75cd30, DESIGN.md Traffic lights): lights only on junctions, a zebra under the
European blue sign on a straight road or a slope, green at rest, peeps pressing on their real walks with top priority (x
then y until walk zones), a full bay counting as no room in place of the bay stop rule, a hillside junction tested.
Lighting every junction of the standing save's 5 biggest towns costs about 2% of its tick, since only lights with
something to do are stepped. Bus bays built 2026-10-20 (jgrpp ee3e854, main beac4c1, DESIGN.md Bus bays): the road
widened at every default drive-through bus stop with a straight taper, a dotted yellow line and glass shelters
(dotted_shelter), the stopping bus drawn in the widening. dashed_pole and plain_shelter are left as scratch builds.
Still to confirm: no light within 2 tiles of a level crossing or beside another lit tile, only the builder removes
lights, one signal's price a tile, a stop beside a lit junction serves one bus a lane at a time (148 trips against 212
unlit), company road junctions show no crosswalks, no posts under a low bridge, walk gaps counted from a walk turn's
end, Clear giving up after 300 ticks, a walk pressing lit tiles one line either side of its way, presses past 46 tiles
of walking dropped, a junction 2 tiles past a zebra holding back tailing vehicles at the zebra while green (the zebra
past a junction no longer does), a vehicle parked inside letting crossing traffic through, one sign sprite per axis, a
zebra's eighth of a tile in YAPF. Left open: a vehicle turning back inside a lit tile skips the light, and a light
another company's new level crossing drops goes with no news and no refund. Crosswalks on every paved junction built
2026-10-20 (969c72a). Redrawn by Gemini 2026-10-20, then a second round after the user's notes (stripes too clean,
boxed_x too yellow, brick plateau reads as dirt) that grains and wears the paint like the ground (4x paint drawn at 2x
shown beside it as an alternative), 4x paint cut on the 2x grid shipped 2026-10-20 (DESIGN.md Junction crosswalks,
contact sheets in art/road_junctions/). boxed_x_paler, picked the same day, gave way to plain with an empty middle on
every junction (user, 2026-10-20, jgrpp 1648902, main 30f0419, shots in art/road_junctions/plain_middle_*.png).
Crosswalks drawn per arm by the engine, so where two crosswalks touch (two junctions side by side, a zebra beside a
junction) only one is drawn, built 2026-10-20 (jgrpp c3ba265, main 83bc208). The 10-bus jam is a stop queue lights
cannot cure, moved to the road stops line. Light posts redrawn by Gemini 2026-10-20 (`slim` shipped, `backplate` and
`push_button` left as scratch options, DESIGN.md Traffic lights, contact sheets in art/traffic_lights/). Country
junctions got crosswalks too 2026-10-22 (jgrpp 5c29b79), and the posts turned to face their traffic, a walk post alone
on an arm no vehicle comes in by (jgrpp 9e1a693, main 7289f13, DESIGN.md Traffic lights, Facing).
