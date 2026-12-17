# World generation
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Raised 2026-10-20 (user): more islands and places hard to reach by land, with industries found only there or far richer
there, so going there is worth it. Islands need transport even when it runs half empty, as real island airlines do.

## Picked (user, 2026-10-29)

Fewer, bigger features: "actual coast towns, actual mountain towns, actual mountains, rivers you can actually traverse
(and not something that's just a pain in the ass to bridge over), islands with exclusive industries". Direction B,
ranges and basins drawn by our own pass over TGP's height, with direction A, placement of towns and industries by the
land, inside it. Not direction C, a region map first. The user's maps today (openttd.cfg): 1024, hilly, variety very
high, smooth, rivers moderate, low water, max height 30, towns low at 20 tiles apart, JGR public roads off.

Room for big stations is a town matter, not terrain, decided under Town generation below. Street rules stay on
[roads-town-streets.md](roads-town-streets.md).

Agreed 2026-10-29 (user): hilly never means all hills, a map holds valleys and big plains too. A 1024 map always
holds at least two important islands. Every count below is a knob in the new game window, beside terrain type and
town count, not seed only. Town generation is part of this work, discussed next.

## Feature list (agreed 2026-10-29, counts are starting values)

Land
- Mountain ranges as ridge lines, 2 or 3 on a 1024 map, each crossed at 1 or 2 passes. A railway crosses at a pass or
  tunnels under the ridge, nowhere else without heavy earthworks.
- Plains between the ranges, wide and flat, where the big towns grow.
- River basins carved from the ridges to the sea: a main river 2 to 4 tiles wide with a flat floodplain 2 or 3 tiles each
  side, tributaries 1 tile. Ships sail the main rivers. Bridging is a choice, since a crossing costs a long span, and the
  river narrows to 2 tiles at a few set fords where a shorter bridge stands.
- Coast with bays and 1 or 2 sea arms. Sea stays low overall.
- Island groups, at least two important islands on a 1024 map (user), each group a few islands, farther from the shore
  than the longest bridge spans (64 tiles in the user's config, so the gap is wide or the water limit comes down).
- Lakes in mountain basins.
- Built 2026-10-29 (`src/worldgen/land_pass.cpp`, branch `world`): our pass reads TGP's height, lays ridge lines through
  the high ground clear of lakes and of each other, and raises each from the land at its foot, with 1 or 2 passes as
  low saddles. Away from the ranges the land is pulled flat to plains, valleys run from each flank and pass down to
  the nearest lake, and TGP's coast, sea and lakes stay.
- Built: knobs "Mountain ranges" (none, few 1 or 2, normal 2 or 3, many 4 or 5 on a 1024 map, scaled by area) and
  "Plains" (small, normal, large) sit under Smoothness in the new game window. Terrain type sets the ranges' height.
  Hilly seed 7: `art/worldgen/land_pass_seed7.png`. The pass's time is under step 2b below.
- Built (step 2, branch `world`, `src/worldgen/`): 1 or 2 sea sides with a coast that rises and falls, bays and 1 or 2
  sea arms. Other lowland water is filled, but the Lakes knob keeps mountain basin lakes and a few plains lakes clear of
  the map edge. Valleys run from the ranges to the sea or through a kept lake to its outflow, on a winding path from a
  cost search, split to tile steps so water flows tile to tile.
- Built: each valley tree's longest path from the sea is a main river, River width tiles wide up to the range foot,
  with a flat floodplain of 2 or 3 tiles each side and 2-tile fords about every 150 tiles. The rest are 1-tile streams
  that climb on straight tiles. A ship sails from the sea to every main river's head (checked in the log). Our rivers
  replace JGR's river generator, which runs only when the pass placed none.
- Built (step 2b): high ground far from ranges and rivers gets valley heads too, so each large plain has a main river
  to the sea or into another river, plus streams. A stream climbs to the plain beside it and lies at its level, a
  trench one level down only where the land rises faster than it climbs.
- Built: island groups in the sea along a sea side, each a 60 to 120 tile main island with a hill and islets, farther
  than the longest bridge from the mainland and from each other. On a 4096 map the groups line up along the coast, and
  not all fit.
- Built (step 2b): each island is 1 to 3 stretched lobes with bays and capes, and an off-centre, stretched hill with a
  second summit. Ridges bend and rise and fall along their length, and tapered spurs leave them at 30 to 55 degrees,
  leaning away from the passes. The pass forces land borders on TGP and runs only for a new game, never the
  scenario editor's random land. About 0.8 s on a 1024 map and 20 s on a 4096 one. Seeds 1, 7 and 11:
  `art/worldgen/step2b_seed<N>.png`.
- Built (step 3): each spur weaves and carries a summit line of its own. A TGP map below height 2 gets a minimal sea
  on its sea sides, with no ranges or rivers. While the pass runs, the Random and Infinite water map edges grey out and
  the water border buttons show Freeform. An island group below 4,000 land tiles, counted where it lies, is laid
  again a little bigger.
- Built: the pass is skipped above 4096 x 4096 with a log line. A 4096 map peaked at 1.2 GB at step 2. Step 2's hilly
  seeds 1, 7 and 11: `art/worldgen/step2_seed<N>.png`.
- Knobs in the new game window, beside Sea level: Island groups (none, few 1, normal 2 or 3, many 4 or 5 on a 1024 map,
  scaled by area, default normal), River width (narrow 2, normal 3, wide 4 tiles, default normal), Lakes (none, few,
  normal, default normal). Rivers "none" turns rivers off, any other amount gives ours.

Towns
- Placed by the land: port towns at bays and river mouths, valley towns along rivers like beads so one line serves
  several, plain towns largest, mountain towns small at passes and in valleys, island towns small.
- Size at generation by place: plain city, river town, mountain village. The coast and mountain tags tourism already
  reads come from the same place.
- Town main roads follow valleys and passes, never climb a ridge.

Industries
- By region, with chains across ranges and sea arms and rich islands, shaped 2026-11-01 on
  [industries-by-region.md](industries-by-region.md).

Reach
- Far places pay: islands and high valleys with richer industries and the tourism pull that exists.
- No bridge reaches an island, by the gap alone, so an island runs on ships or planes.

Plumbing
- Our pass runs after TGP's height and before rivers, towns and industries, deterministic from the seed, a few seconds on
  a 1024 map. A heightmap game and the scenario editor skip it.
- Knobs in the new game window (user): ranges, plains share, river width, island groups.

## Town generation (agreed 2026-10-29)

The user on today's town generation: "pretty... bad". Fewer towns and much more spread than stock. Growth rules (main
roads, ring roads, one-way pairs, districts, hamlets as districts, few closes) stay on roads-town-streets.md. This is
the state a 2020 game starts in.

- Size pyramid set by the land, not by count. On a 1024 map: 2 or 3 cities of 15 to 25 thousand on the plains and at
  the best port, 10 to 15 towns of 3 to 8 thousand on rivers and the coast, 40 to 60 villages of 300 to 1,500 in
  valleys, mountains and on islands. The town count knob scales the whole pyramid.
- Shape by place: a port grows along its waterfront with a dock quarter, a river town sits on both banks with one bridge
  its main road crosses, a valley town runs long and thin along the valley road, a plain city is round with ring roads
  from the start, a mountain village is one street. Shape is which main roads generation lays first.
- Quarters (user, 2026-10-29): a city is made of quarters, not one carpet of houses, "i want the cities to feel more
  like actual cities". Green spaces as strips, circles and squares for the residents, warehouse districts, run-down
  parts, old neighbourhoods, all laid at generation whatever the player means to build, by the settlement's size and
  type. They are the district pieces picked 2026-10-22 on roads-town-streets.md, broadened. Any quarter can be cleared,
  at its own price.
- Room for stations falls out of the quarters: the strips, 3 to 5 wide and 8 to 12 long along a city axis and touching a
  main road, are where a city station fits. Circles were dropped, since a station is a strip. No edge stations laid by
  generation, the player builds those.
- Station ring (defaults 2026-11-01): a company's first rail station in a town of at least 2,000 residents keeps a ring
  4 tiles wide round its rail tiles where the town builds no new house or road, so the station can grow. The ring
  follows the station as it grows, and houses already there stay. Later stations of that company in the town get none,
  and if the ring station goes, the company's next rail station there takes the ring.
- Built 2026-11-02 (`peep_town.cpp` `StationRings`, commit dd1552b033): a ring station must lie within its town's
  edge zone, so a freight station out among the fields does not take the ring. The ring stops town houses and stores,
  new town road tiles, and bridges and tunnels whose span crosses it. Renewal skips a house in the ring, so the houses
  there stay. The rings are listed at the first ask and dropped at each game loop's start and end, so a joining client
  lists the same ones.
  `art/worldgen/station-ring.png` shows a town grown 40% before and after.
- Density: not ultra packed. A city's centre is dense, the rest spread, so building in a city stays possible. Growth
  both spreads a city and densifies parts of it. Generation builds the skeleton (main roads, bridge, ring) then fills
  with the normal growth rules to the target size, so the two never disagree.
- Country feel: paved rings in cities, grass verges on the outer ring, villages fully country.
- Quarter list per settlement type (default picked 2026-10-29, user: "fine", more ideas welcome). City: an old town
  centre of narrow streets round a main square with the town hall, two or three green strips along the axes, a park
  square, a warehouse district on the ring road where the rail side is, an old works quarter, a run-down quarter, new
  estates at the edge, allotments, a sports field, a cemetery, a dock quarter with a promenade if a port. Town: old
  centre and square, one green strip, allotments, one warehouse yard, a sports field, a cemetery. Village: one street,
  a green, allotments. Mountain town: terraces up the slope, the street zigzags. River town: a bridge quarter each
  side. The strips are where stations fit, and the station end of a strip points at the square.
- Quarters are zones a town gets as its residents cross size steps, at generation and in play (user, 2026-11-11), on
  [quarter-zones.md](quarter-zones.md), built 2026-11-11 with its fill times and residents per tier there.
- Built (step 3, branch `world`, `src/worldgen/towns.cpp`): the pass scores sites by kind (port at a bay or river
  mouth with room behind, river, valley, pass, island, plain) and picks the pyramid best first, spread by a per-tier
  distance bonus and kept apart by a box. The town count knob scales it, low keeping the counts above. Each town is
  founded small, then all grow round-robin by the normal growth rules to their tier's size, main roads only after a step
  that grew. Coast and mountain tags come from the same plan. Hilly seeds 1, 7 and 11 hold 2 or 3 cities of 15 to 25k,
  10 to 14 towns and 47 to 56 villages, 119k to 162k residents, in 5 to 9 s against stock's 3 s. A 4096 map holds
  1,072 towns and 2.6M residents in 93 s: 21 s land pass, 7 s founding, 54 s growth. Pictures:
  `art/worldgen/step3_towns_seed<N>.png`, close-ups `step3_{city,port,river,valley,mountain}.png`.
- Built (step 4, branch `world`, `src/worldgen/town_skeleton.cpp`): after founding, a path search lays each town's main
  roads by place: a port or coast town's road along its waterfront, a river town's road over the river on one bridge,
  a valley or pass town's street both ways along the headings that stay level, a plain city's ring with four arms. Then
  a main road joins each pair of neighbours the growth rule joins, inside the same search lens so growth lays no second
  one, and a town with no pair joins its nearest town within 256 tiles. Roads keep under the higher end plus 2 levels
  where they can, so they follow valleys and passes round the ridges. A town under 2,000 that is not a city keeps grass
  verges up to its centre, and paves them only from 2,400, so one hovering at the line never flips. Every planned town
  stops growing after 4,800 steps with no new resident, measured in [quarter-zones.md](quarter-zones.md) Built.
- Built: hilly seeds 1, 7 and 11 lay 64 to 76 roads between pairs, 30 to 36 bridges and 8.2k to 9.1k tiles in 0.2 to
  0.3 s, with whole runs of 5.0 to 8.1 s. Every town reaches 90% of its target except one island village on seed 11.
  Step 3's boxed port, its 0.3k river town on seed 7 and its sparse roads are gone. Pictures:
  `art/worldgen/step4_towns_seed<N>.png`, close-ups `step4_{city,port,river,valley,mountain}.png`.
- Built (step 5, `town_cmd.cpp` `MainRoadTakesStreet`): growth joins a street to a main road only 4 tiles or more
  from the road's nearest junction, in `GrowTownInTile` and in `CmdBuildRoad` for the town, so a ring and its arms keep
  long unbroken runs and the grid meets them without swallowing them.
- Built (step 5, `town_skeleton.cpp` `Straighten`): a road between towns is found as before, then each stretch is
  replaced by the longest run that costs at most 130% of the stretch plus 3 steps. Since diagonal roads step 6, the run
  is straights and diagonal piece runs ([roads-diagonal-rings.md](../roads-diagonal-rings.md) Shape ways). Shape roads
  straighten too. With runs in place of treads, every town but a few island villages reaches its target on the ten ring
  seeds, as before, where plain straightening once cut a port city's growth by a third. A road between towns may run
  along or cross a third town's road, and the growth rule's search walks through it, so growth reads the towns as
  joined.
- Built (2026-11-27, `town_cmd.cpp` `CutBoxedTownStreet`): an island village whose street ends all stop at the shore
  lined every street with houses and stopped far under target. When the fill gives up on it, it clears a house
  with open land behind, where a house fits beside the new street, and lays a side street there, up to 4 times while
  each cut adds people. On the ten ring seeds, towns under 95% of target fell from 3 to 1, a village that fills its
  island, with 0.16% more growth steps. In play, a walled village grew about one house in 66 tries, since its gardens
  stayed shut. A boxed-in town now fills a garden from a random open street end when it finds no plot of its own. After
  70 more misses in a row it cuts a street. In 22 months the walled villages of seeds 6 and 8 went from 49 and 52 town
  tiles to 64 each, where the old build grew none, and an open town grew as before (174 tiles against 175).
- Built (step 5, `LayGreenStrips`): a city gets 2 green strips, 3 from a 20k target, and a town from 5k gets 1. A strip
  is 3 to 5 tiles by 8 to 12, the largest that fits on open land with at most one level of rise, beside a straight
  main road run from 6 tiles off the centre out to 0.22 times the target's square root, runs toward the centre first.
  Each lies on another side of the centre and a third of that reach from the others. A river city whose main roads
  near the centre are all staircases gets them end-on to a road instead. Look: grass, with trees on every other edge
  tile. Growth lays no house or road on a strip (`InTownKeepOut`, as for a station ring), the player still can. Strips
  are saved in `GRNS` (docs/peeps-save.md).
- Built: on hilly seeds 1, 7 and 11 the skeleton pass with strips takes 207 to 320 ms against 199 to 304 ms at step 4,
  and whole runs 5.0 to 8.1 s as before. They lay 14, 16 and 9 strips, and 3 of the 32 towns due strips got none for
  lack of open land by a main road. After the fill and 2 months of play no strip holds a house or town road. Picture:
  `art/worldgen/step5_city.png`.
- Measured: on the bench map (`peep_bench.sh`, seed 42) the fill grows its towns in 2.4 s against 1.5 s at step 4.
  Without strips it takes 1.7 s: towns grow around a strip by the normal growth rules, which nearly doubles a city's
  growth steps. Game ticks cost the same, and the whole bench reads 8.6 s against 7.1 s.
- Open after step 5: main roads and streets share their sprites, so a ring reads only through its unbroken runs. Pick:
  give main roads a look of their own, such as a tree-lined verge, in the roads set. Valley villages grow compact, not
  long and thin, and pass villages add side streets to their one street. A village's grass verges give its bus bays no
  taper, as at any country stop.
- Decided 2026-11-02: the fill keeps its 0.7 s for strips, since it costs only while a map is made. Turning growth
  walks back at a strip's edge would change how towns grow. Letting `IsRoadAllowedHere` refuse a strip made the fill
  slower, since more streets then search for a join.
- Step 4 defaults kept by the user 2026-10-30: cities keep their paved zone rings and only villages change, village
  bus bays stay country stops, and coast towns get waterfronts as ports do.
- Open: `UpdateTownHomes` peaks at 9.1 ms on a 24.7k town. Pick: spread it over ticks with a per-town cursor and its
  partial sums saved in `PEEP` (a version bump), since grocery state changes meanwhile and a joining client must match.
- Demolition is a cost, not a permission (user): the local authority never blocks it. Its four deals are on
  [local-authority.md](local-authority.md).
