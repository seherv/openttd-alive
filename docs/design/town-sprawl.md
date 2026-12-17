# Town sprawl (2026-10-03)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Built in commit 7f72ad2: houses thin out towards the edge. Satellite suburbs in commit 31af35e, hamlets in 9713d70.

- A plot is always built in the core, where its squared distance from the centre is under a quarter of the town's house
  count, counting at least 8 houses so a small new town has plots to fill (2026-10-04). Past that the chance falls to 1
  in 8 at 1.25 times the house count and stays there. Each plot draws once from its tile, so it stays a garden until the
  town grows enough to fill it. Gardens stay grass: planted trees would cost a company 35 rating per tile cleared, and
  the edge is mostly gardens.
- A failed growth search tries again with gardens open 1 time in 32. A town under 5,000 residents is boxed in by
  water, slopes, other towns or a ban on town roads when its home tries miss a plot 70 times in a row. It then looks for
  a plot of its own first, else fills a garden from a random one of its open street ends, since the 1 in 32 alone left
  a walled island village nearly still. After 70 more misses in a row with town roads allowed, it cuts a street through
  one of its houses.
- Side streets branch with the plot chance squared, so the edge gets long roads with houses along them, not a maze of empty streets. Grid layouts thin their cross streets the same way.
- Outside the town's inner zones, workplace types are picked with their weight scaled by the plot chance, so jobs gather in the centre.
- The growth search runs twice as long. A growth step that only laid road waits half the usual time, since sprawl lays more road per house, unless a game script set the town's growth rate.

Measured on a 512 map with ITL Houses, 89 towns, seed 42, no companies, against the build before:
- Grown to four times their houses (original layout): land within 3 tiles of a house +24%, residents a stop on a town road catches 136 against 193 (-29%), road tiles per house 1.65 against 1.18. The five largest towns reach 25 to 58 tiles out instead of 25 to 28.
- Other layouts, same test: better roads -34% per stop (road per house 0.83 to 1.19), 2x2 grid -37% (1.41 to 2.26), 3x3 grid -34% (0.95 to 1.45).
- 20 years on their own, unserved: 850 new houses against 877, a stop catches 114 against 149.
- Towns at map creation hold 6% fewer people.
- An edge chance of 1 in 4 gives -18% per stop and +17% land.
- Three times the land is out of reach without empty road mazes: a road tile has two plots beside it, so thinner plots mean more road per house.

Satellite suburbs (2026-10-04):
- A town past 2,000 residents, or a city past 1,000, keeps one satellite plus one per 4,000 residents, up to 4. Its houses belong to the town.
- On 1 in 32 growth steps a town with room looks for a site past its thinning and at least 16 tiles out, beyond walking
  range of the centre. The band reaches to 4 times the town's house count in squared tiles. It takes a road near a
  station up to 4 passenger links out from a station near the town (the station itself when no road is near), else a
  road in the band the town may grow along. The chosen tile must be closer to this town than to any other, 12 tiles from
  its other satellites and 4 from the map's edge.
- 1 in 4 growth steps grow a satellite instead of the centre. A satellite has its own dense core, sized by the houses it has built plus 8, and its plots sit in the edge zone, so it gets small homes and few shops.
- When the town's own thinning reaches a satellite, it merges back into the town, and the town may start a new one further out. A satellite that goes 32 of its growth steps without a new house gives up its place, so one boxed in by water or another town does not hold it for good. Its houses stay.
- Only natural growth starts satellites. Expanding a town from the scenario editor or a game script grows the ones it has but starts none.

Measured on the same map:
- 20 years unserved: towns barely grow, so 3 satellites hold 9 to 13 houses each. Residents and land match the run without satellites.
- A plane line from the largest town to an airport 20 tiles out: a satellite started at the far airport, with 8 houses after 5 years and 45 after 10. By year 20 the town had 8,273 residents and had absorbed it, with new satellites 30 tiles out.
- Four towns with plane lines, 30 years: 12 satellites, the largest 84 houses. The biggest cities absorbed their first satellites and started new ones 30 to 44 tiles out.
- The same with a 3x3 grid layout: satellites grow along the grid roads, up to 101 houses.
- Growth forced to four times the houses matches the build before, since forced growth starts no satellites.

Hamlets (2026-10-04):
- A town past 1,000 residents now and then founds a hamlet, a new town with its own name, rating and growth. It keeps one small hamlet plus one per 4,000 residents, up to 4. A hamlet past 1,000 residents no longer counts against its founder and can found its own.
- On 1 in 64 growth steps a town with room looks for a site past its satellite band and at most twice as far out. It
  takes a clear tile within 3 tiles of a station up to 4 passenger links out, else a clear tile beside a road. The site
  must pass the game's own checks for founding a town (minimum town distance, flat land, room around it), lie outside
  every town's thinning, keep the minimum town distance from every satellite, and sit on the grid for grid layouts. The
  hamlet takes its founder's road layout.
- A hamlet starts as a small founded town. Every core counts at least 8 houses, since a small town's core was only its centre tile and it came out with 1 or 2 houses. Hamlets now start with 2 to 7 houses, mostly 4. Towns with 8 or more houses grow as before.
- A hamlet that starts without residents (all its first houses shops or still being built) stays, as a town founded by hand does. Deleting it mid-game could fail on a company road it joined.
- No news item until a design pass. AIs and game scripts get the usual town founded event. The setting "Big towns found hamlets" (Environment, Towns, on by default) turns them off (2026-10-04). The game's own town founding setting only covers players.
- Only natural growth founds hamlets.
- Founding points road tiles that are now nearest to the new town at it in one pass over the map, comparing each tile's
  stored town with the new one. The game's own founding cleared and recounted every road tile with a search for the
  nearest town. Both give the same result, since growth only reads the nearest town of town owned roads, which hold
  their owner. The same pass refreshes the one-way road state around the new town's roads, which the game skipped while
  founding. Player founding uses the same path.

Measured on the same map:
- 20 years unserved: 1 hamlet, 7 houses, from a town whose own roads reached past its satellite band. Unserved towns rarely lay road that far out, so hamlets follow the network.
- Plane lines from the four largest towns to airports 40 tiles out, 30 years: 6 hamlets. The one at one far airport reached 79 houses and 1,514 residents, the one at another 386 residents. Hamlets away from the lines stayed at 1 to 6 houses.
- The same with a 3x3 grid layout, where towns grow much faster: 23 hamlets, all on the grid, three past 1,000 residents.
- Growth forced to four times the houses matches the build before (109,759 residents against 109,662).
- Site search on a 4096 map with about 2,800 towns, every clear tile in the band a candidate: 2 to 3 ms. Checking every town for every candidate took 20 to 45 ms. Checking only the towns that can reach the band gives the same hamlets.
- Founding costs one pass over the map, about half a nanosecond a tile: 1 ms on a 1024 map, about 10 ms on a 4096 map, 32 to 45 ms on an 8192 map.
- 1024 map with 4 AIs and 9,692 company road tiles, 88 hamlets founded with raised odds: after each founding every road tile's town matched a full recount, and the census matched a build using the game's recount.
- Dedicated server and joining client, 66 hamlets founded in six months on the 512 map, and 100 on the 1024 map with 4 AIs: identical censuses, peeps_check ok, no desync. A save reloads with its hamlets, and a save from before hamlets starts founding them.
