# World generation: current rules

How a new world is made (ranges, rivers, coast, islands, the town pyramid and skeleton), where each industry type is
founded, quarter zones, town shapes for reach, and the names of towns, stations and districts. The decision pages at the end
give the reasons and lose to this page where they disagree.

## Land pass
- Our pass runs for a new game only, after TGP's height and before rivers, towns and industries, deterministic from
  the seed. A heightmap game, the scenario editor and a map above 4096 x 4096 skip it. About 0.8 s on a 1024 map.
- Hilly never means all hills. A map holds ranges, wide plains, basins, a coast and islands (user, 2026-10-29).
- Ranges are bent ridge lines with spurs. Each crosses at 1 or 2 passes (low saddles). On a 1024 map the Mountain
  ranges knob gives none, few (1 or 2), normal (2 or 3) or many (4 or 5), scaled by area. Plains is small, normal or
  large. Lakes is none, few or normal.
- The coast has 1 or 2 sea sides with bays and 1 or 2 sea arms. Other low water is filled.
- Rivers are ours, JGR's generator runs only when the pass placed none. Valleys run from the ranges to the sea or
  through a lake to its outflow. A tree's longest path is a main river, River width tiles wide (narrow 2, normal 3,
  wide 4) with a flat floodplain 2 or 3 tiles each side and a 2 tile ford about every 150 tiles. The rest are 1 tile
  streams. A ship sails from the sea to every main river's head. "Rivers: none" turns them off.
- Island groups lie along a sea side, farther from the mainland and each other than the longest bridge spans, so only
  ships and planes reach them. A 1024 map always holds at least two important islands (user, 2026-10-29). A main
  island is 60 to 120 tiles across with a hill, plus islets. The Island groups knob is none, few (1), normal (2 or 3)
  or many (4 or 5), scaled by area.
- Code: `docs/worldgen.md`

## Town pyramid
- Towns are placed by the land, not by count. On a 1024 map, 2 or 3 cities of 15,000 to 25,000, 10 to 15 towns of
  3,000 to 8,000 and 40 to 60 villages of 300 to 1,500. The town count knob scales it all.
- A site is scored by kind (port, river, valley, pass, island, plain). Best sites fill the pyramid first. Plain cities
  are largest, mountain towns small at passes and in valleys, island towns small. The kind sets the coast and mountain
  tags tourism reads.
- Each town is founded small, then all grow round-robin by the normal rules to their target. A planned town stops
  after 4,800 steps with no new resident. A boxed-in island village cuts a side street through a house.
- Code: `docs/worldgen.md`

## Town skeleton
- A path search lays main roads by place. Port or coast, a road along the waterfront. River town, a road over the
  river on one bridge. Valley or pass town, a street both ways along level headings. Plain city, a ring with four arms.
- A main road joins each pair of neighbours the growth rule joins, and a town with none joins its nearest town within
  256 tiles. Roads stay under the higher end plus 2 levels where they can, so they follow valleys and passes. A stretch
  becomes the longest straight or diagonal run costing at most 130% of it plus 3 steps.
- Growth joins a street to a main road only 4 tiles or more from the road's nearest junction.
- A town under 2,000 that is not a city keeps grass verges to its centre and paves them from 2,400. Cities keep paved
  rings. Village bus bays stay country stops.
- A city gets 2 green strips, 3 from a 20,000 target, and a town from 5,000 gets 1. A strip is 3 to 5 tiles by 8 to 12
  beside a straight main road run, grass with trees on every other edge tile. Growth builds nothing on it.
- A company's first rail station in a town of 2,000 or more keeps a ring 4 tiles wide where the town builds no house,
  road, bridge or tunnel span, if the station lies in the town's edge zone. Later stations get none, and the next one
  takes it when the ring station goes.
- Demolition is a cost, never a permission (user): see [council.md](council.md).
- Code: `docs/worldgen.md`, `docs/peeps-save.md` (the `GRNS` chunk)

## Industries by region
- The region is read from the map when an industry is placed, at generation, in play and for a prospect. The scenario
  editor skips it. A type's region comes from its first produced cargo.
- Hills are height 5 up or 25 sloped tiles of a 7x7 window, hillsides hills up to height 12, plains below both with at
  most 12 sloped tiles. Coast is within 6 tiles of sea that reaches the map edge. River banks are within 3 tiles of a
  river. An island is a landmass of 100 tiles or more other than the largest.
- Coal and iron ore mines on hills. Forests on hillsides (user). Arable, mixed, dairy and cotton farms on plains. Sand
  pits on low river banks and the coast. Oil wells on islands only (user), refineries on the coast. Mills, plants,
  factories and food works on plains within 32 tiles (x plus y) of a town centre (user, 2026-12-04). Greenhouses within
  24 tiles of a town centre and not within 16. A type built on water uses its own check.
- A region under 64 core tiles (3x3 square wholly in it) falls back. Hillsides to hills, a greenhouse to plains near a
  town, plains near a town to plains, then anywhere. Others fall back to anywhere. Islands fall back to the coast only
  when none exist.
- Islands are rich (user). An island industry makes twice the mainland output per worker at the mainland job count,
  set when its crew starts. Wells keep 15 tiles or more apart. Elsewhere one industry of a type stands per town.
- Crews, output and sizes: see [industries.md](industries.md).
- Code: `docs/peeps-industry.md`, `docs/industry-sizes.md`

## Quarter zones
- A zone is a saved box per town with a kind. Green strips are one kind in the same list.
- A town gets a step's zones as its residents cross it, at generation and in play. 300, allotments of 2 to 4 plots.
  3,000, a warehouse yard of 2 or 3 halls, allotments of 4 to 6 plots, a sports field. 10,000, a warehouse district of
  4 to 8 halls facing the biggest neighbour, and a works quarter (12 to 20 rows round the works, only while
  generating). From 20,000, one more zone every 10,000, in turn allotments, sports field, warehouse district. Without
  our house sets only strips exist.
- A site is open land by a main road, else by the outermost road, within 6 tiles of a house outside zones. A step with
  no room retries every 100 residents in the fill, then monthly in play.
- A district is a block of two lines of halls across one street, else a line, facing the biggest neighbour first. A
  works quarter has rows on both sides of its street, the works mid-side, backyards behind.
- Growth in a zone builds only its kind or leaves the plot empty. Roads keep out of green, allotment, pitch and works
  zones. The player can build anything in a zone.
- Cemetery, park square, old centre and dock quarter have no tiles yet. A resort promenade is another zone kind: see
  [town-life.md](town-life.md).
- Code: `docs/worldgen.md`, `docs/peeps-towns.md`

## Town shapes for reach
- Reach is not raised and a walk never crosses a house. The rules change where houses stand.
- A house facing a street or footpath is entered only from that side. A house with no street front is entered from its
  open side or a reached neighbour, whichever is shorter. The zone flood and the walk graph read the same map.
- Growth builds a back house only where its plot touches a street, a footpath or open land leading to one, and not on
  a plot that takes another back house's last way in. Engine placed stores follow it. A refused plot gets a backyard.
- Gardens line up across a block, so two gardens face each other and make a walk-through gap.
- Footpath passages are spaced 2 tiles at least (user, 2026-11-11). Footpaths toward stops are not laid (user).
- Code: `docs/walk-zones-lights.md`, `docs/peeps-roads.md`

## Town names
- Two styles in the Town names dropdown, "Bugos (Spanish)" and "Bugos (English)". The style is picked with the world
  and never changes. Spanish is the default whatever the interface language.
- Every name holds a creature (bird, fish, bug and the like) on a Spanish structure, except the abstract shape.
  Castilian shapes only. Game text says bugo and Bugos, never "bichos" (user).
- Shapes. Head + de + creature 28% (Valle de las Gaviotas, Seagull Valley). Fused head 14% (Valdegaviotas). Saint 10%
  (Santa Cruz del Grillo, Holy Cross of the Cricket). Place-of word 9%. Creature alone 9%. Canta- 7%. Bena- 5%. Casa-
  4%. Sibling 4%. Abstract 4% (Rincón de la Victoria). Hyphen 3%. Seaside 3%.
- Spanish keeps de and articles lower case. English title-cases every word, qualifiers first (Upper), site tails last
  (on Sea). Saints keep "of the".
- At most 31 characters. Length and uniqueness are checked in the style's own language. The name is a function of the
  32-bit seed, rebuilt on display.
- The founding site kind picks the head two times in three, and a water site draws water creatures half the time. A
  land site never names a sea or river creature. Hamlets read coast or mountain from tags, other foundings are land.
- A hamlet half the time reads as its founder's words with Pueblo or Costa.
- Peep personal names stay Spanish in both styles (user, 2026-11-11).
- Code: `jgrpp/src/townname.cpp`, `jgrpp/src/table/townname_bugos.h`. Reordering a draw renames every town.

## World language
- The world's language is English in a Bugos (English) world and Spanish in any other (user, 2026-11-13).
- In the world's language. Station names and signs, district labels, depot, hangar, waypoint and buoy names, industry
  and store names, company default names, default sign text.
- In the interface language. Every window and news text around those names, cargo, engine, vehicle and group names,
  the house catalog. A name a player typed shows as typed.
- Company default names are built in code, so every client picks the same one.
- Code: `jgrpp/src/strings.cpp` (`WorldLanguageScope`, `WorldString`)

## Station names
- A station is named once, when founded. A word is used once per town across all kinds. An industry within 7 tiles
  names the station first.
- Each kind has its own list. Rail, the town name, Mercancías (Goods) by a warehouse or works zone, "Apeadero de"
  (Halt) when no house is within 6 tiles, Central, landmarks, compass, stock's numbered fallback. Bus and tram, Plaza
  Mayor, landmarks, Estación, road words, street words, compass. Truck, Polígono, district and road words, Almacenes,
  Muelle de carga. Dock, Puerto on the sea, Embarcadero on a river or lake. Airport, Aeródromo (small) or Aeropuerto.
- Landmarks are read on the station's tiles, then a ring of 4 tiles, nearest first. El Alto is 2 levels or more above
  the centre. Plaza Mayor needs the centre within 4 tiles.
- Spanish joins town and word with a hyphen, English with a space. A bus, tram or truck stop named from these words
  shows only the word on its map sign. A renamed station shows its own name.
- Ronda is a stop on a city's main road, 8 to 40 tiles from the centre, where the road wraps 5 of 8 octants. Carretera
  is a stop on the main road 6 tiles or more out, toward a main road neighbour whose name is 12 characters or fewer
  (user, 2026-11-12). Each once per town.
- The rename box has an Ideas dropdown offering every word that fits, in founding order.
- Code: `jgrpp/src/station_cmd.cpp` (`GenerateStationName`), `docs/peeps-save.md`

## District names
- A satellite suburb names a district when its first house stands. A town names one at each zone step from 3,000,
  10,000, then every 10,000, on the largest zone that call laid.
- The name is one of 38 (22 barrio names, 16 Bugos creatures), then Barrio (Quarter) once all are used.
- A map label in small white font with a shadow, shown at normal zoom and closer, hidden with the town names. A stop
  takes the nearest district whose reach holds it, each once per town.
- Code: `jgrpp/src/peeps/peep_district.cpp`, `docs/peeps-save.md`

## Town sets
- House sets are vanilla, ITL Houses and Central European Towns. Jobs per resident run 1.19, 0.58 and 0.51, where real
  countries sit near 0.5. See [town-needs.md](town-needs.md) for jobs.
- Code: `docs/sets.md`

## Open
- Main roads share their sprites with streets. Pick, a tree-lined verge in the roads set (default). Valley villages
  grow compact, not long and thin. See [world-generation-for-reach.md](../design/world-generation-for-reach.md).
- `UpdateTownHomes` peaks at 9.1 ms on a 24,700 resident town. Pick, spread it over ticks. Same page.
- Region thresholds and the 15 tile well spacing are defaults. See
  [industries-by-region.md](../design/industries-by-region.md).
- A stop in a district takes its name after the landmark words, a pick the user has not seen. See
  [station-names.md](../design/station-names.md).
- Catalan, Galician and Basque town names come later. See [town-names.md](../design/town-names.md).

## Decisions
- [World generation](../design/world-generation-for-reach.md): ranges, basins, islands, the town pyramid, skeleton,
  strips and knobs. Read before changing the land pass or town founding.
- [Industries by region](../design/industries-by-region.md): where each industry type is founded, rich islands. Read
  before changing industry placement.
- [Quarter zones](../design/quarter-zones.md): where towns lay quarters and what grows in them. Read before changing
  either.
- [Stranded houses and town shapes for reach](../design/stranded-houses-and-town-reach.md): back houses, gardens,
  passages. Read before changing town growth or the zone's enclosed test.
- [Town names](../design/town-names.md): Spanish birds-and-bugs names, the study of real Spanish names. Read before
  touching `townname.cpp`.
- [Station names](../design/station-names.md): context words, a pool per kind, districts. Read before touching
  `GenerateStationName`.
- [World language](../design/world-language.md): names of world things in the town names' language. Read before
  formatting a name.
- [Town sets](../design/town-sets.md): the three house sets compared. Read before picking house sets.
