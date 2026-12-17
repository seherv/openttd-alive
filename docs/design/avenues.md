# Avenues: main roads as one-way pairs in big towns

Town streets and main roads are on [roads-town-streets.md](roads-town-streets.md), the skeleton that lays main roads
at generation on [world-generation-for-reach.md](world-generation-for-reach.md).

## Asked

- Picked 2026-10-22 (user): big towns build their main roads as one-way pairs, two lanes each way, and keep local
  streets two-way. Not built: it waited for the road type talk, and the skeleton (2026-10-30) laid two-way main roads.
- The user, 2026-11-14: "they don't necessarily have to be contiguous and have a median, sometimes avenues in towns
  are just two slightly separated one way roads that are connected every now and then and even have buildings between
  them". So two forms: a boulevard, the carriageways side by side with a median, and a split pair, two one-way streets
  a block apart with houses between, joined by cross streets now and then.
- Two lanes each way needs a pair: a one-way tile runs both its lanes one way and JGR lets vehicles keep to the
  overtaking lane, while a two-way tile has one lane each way.

## Engine facts the build rests on

- Only a straight road piece takes the one-way flag. A corner between one-way tiles takes their state through JGR's
  cached one-way state, so a bend or a staircase stays one-way as long as a straight tile lies on each side of it.
- `CmdBuildRoad` refuses a junction on a one-way tile, so town growth cannot add a side street to an avenue today.
  Growth needs to clear the flag on the tile it turns into a junction, which the main road junction gap of 4 tiles
  keeps apart from the next one.
- A T junction between one-way tiles is a one-way side junction, where traffic keeps both lanes, only on the kerb
  side. The far side (`RCOWS_SIDE_JUNCTION_FAR`) is built for motorways only. A boulevard's side streets join on the
  kerb side. A split pair's inner side faces the block between, the far side for one of its streets, so that rule
  extends to one-way main roads.
- Traffic lights skip a junction beside another lit tile, so two crossroads side by side take one light.
- A median tile kept free of houses is a green strip 1 tile wide: grass with trees, kept out by `InTownKeepOut` and
  saved in `GRNS`, with no new art.

## Defaults (unless the user objects)

- Towns that get avenues: cities and towns planned at 5,000 residents or more, the line green strips use.
- Roads: the skeleton's main roads from the centre out to the town's reach: a city's ring and its four arms, a port's
  waterfront, a river or valley town's road through its centre. Each avenue narrows back to a two-way road at the
  town's edge, before a bridge, and where the land leaves no room for the second street, so a river town keeps its one
  bridge.
- Directions follow right-hand traffic: the carriageway on the right of its heading runs that way.
- Split pair: 2 or 3 tiles of houses between the streets, joined every 6 to 10 tiles. Boulevard: cross streets
  every 6 to 10 tiles through the median.

## Agreed (user, 2026-11-14)

- A boulevard's median is a tree tile: carriageway, grass and trees, carriageway, 3 tiles wide.
- Generation only: a town crossing 5,000 in play keeps its two-way main road, so no player stop changes under them.
- Where each form goes, partly by history and partly by the seed (user: "by history is fine sometimes, some other
  times having a completely random seed decide it is fine too"). Each town draws one of the two, half each (my
  default):
  - By history: the ring and the waterfront are boulevards, where walls and quays stood. Other avenues inside the old
    centre are split pairs, and those past it are boulevards. The old centre is the ring, or half the town's reach in a
    town with no ring.
  - By the seed: each avenue is a boulevard or a split pair, half each.

## Build plan

The avenue step runs in `LayTownSkeletons` after the green strips, so an avenue takes the side a strip left free.

- Runs: the straight stretches along one axis of the town's main roads within its reach (`Reach(plan, 0.22, 12,
  40)`, the strips' reach), split where another main road crosses or joins, 8 tiles or longer. A staircase stays
  two-way: only straight tiles take the flag, and corners between two junctions keep no one-way state.
- The second carriageway runs beside the run, 2 tiles off for a boulevard and 3 or 4 for a split pair (2 or 3 tiles of
  houses between). The side with the longer stretch of room wins, the outer one on a tie.
- Room at each step: open land not in a zone, or a road running across, which becomes a crossing. A road along the
  run, a house, water, or another avenue's median or block ends the stretch. A road reaching only partway across is
  completed to the second carriageway.
- Each end joins a road the second carriageway meets one tile on, such as a ring, or turns back to the run in a link.
  Junction and corner tiles are flat.
- Cross links every 6 to 10 tiles where no crossing stands: a main road tile through a boulevard's median, a street
  across a split pair's block.
- Flags go on every straight tile of both carriageways and the two end links, by right-hand traffic: the carriageway
  on the right of its heading runs that way. Cross links and crossings stay two-way, so traffic can turn back there.
- A boulevard's median stretches between crossings become 1-wide green strips, zoned so no house or road takes them.
- `CmdBuildRoad` lets a town or company join a town's one-way road and clears the flag on that tile, so growth adds
  side streets at the main road gap of 4 and a player can join a depot or a road (my default, as with any town road).
  A player's own one-way roads still refuse junctions.
- The far side junction rule covers town roads as well as motorways.
- World generation leaves the cached one-way state unset, so it is recalculated once after public roads.

## Built

- Built 2026-11-14 in jgrpp 1ab441a4e3 (engine rules) and 45864d1876 (the avenue step, `LayAvenues` in
  `src/worldgen/town_skeleton.cpp`). `peeps_roadtypes list` dumps each one-way tile and counts stale cached states.
- An end joins a road across only when that road is two-way, so an avenue never cuts into another one's one-way
  tiles. A crossing next to an end link becomes the end, and a cross link keeps 4 tiles from a crossing, so no two
  junctions sit side by side on a carriageway, which would leave the tile between them two-way.
- A town bridges over one-way roads it may not join, but no longer over its own avenues, which it joins.
- The cached one-way states are recalculated after public roads and again after a Game Script's generation ticks.
- Nine seeds (1 to 8, 11), every avenue step under 1 ms: 3 to 7 boulevards and 1 to 9 split pairs a map, 71 to 167
  avenue tiles, 0 refused. Seeds 1, 7 and 11 against the baseline: skeleton time within run noise, residents -150,
  +447 and +202, and every town with avenues reaches its target. 0 stale cached states, 0 dead ends, 0 houses in
  medians, split pair blocks 98% houses, and growth adds side streets on the kerbs.
- A bus on a split pair (seed 1) and on a boulevard (seed 7) drove about 16,000 tiles each with no move against a
  one-way. A company road joined a split pair and cleared the flag on that tile only, and a player's own one-way road
  still refuses a junction.
- A city's ring is a boulevard of its own, laid by the ring step (Ring boulevards below).
- Rail cannot cross an avenue at grade, since JGR refuses a level crossing on a one-way road. It crosses by bridge.

## Ring boulevards (agreed 2026-11-14)

- Asked: rings got almost no boulevards (Built above). Options drawn on one ring of radius 20:
  boulevard pieces on the ring's straight sides through the arm joins
  cover 52 of 160 ring tiles, a second ring all the way round covers all 160 for 300 tiles of land against 104. The
  user called the pieces "completely pointless" and picked the second ring ("yes, d").
- The arms inside a ring stay two-way, in towns placed by history and by the seed (user: "arms two way too, in both
  cases (though obviously it depends on town size)"). Only cities lay a ring, so the rule only reaches them. Today
  `FindAvenueRuns` takes every straight main road run of 8 tiles or more, so the arms became avenues.
- Asked 2026-11-15, after the build: towns without a ring keep their main roads as avenues (user: "keep them
  avenues"). The growth guard spares 1 corner per junction, shown with a 2-corner bend allowed and a 3-corner bend
  refused (user: "1, as now").
- Generation got slower (Built below). The user chose to cut the cost of each growth try with towns unchanged, over a
  ring with more links through the median.
- Asked 2026-11-20: most places lost from diagonal ring arcs lie beside a ring fallback (Built below). The user lets
  the carriageways part there ("you can be flexible with the outer and inner rings separating once in a while"). The
  second ring keeps its own octagon line past an inner fallback, houses fill the gap as in a split pair, and the arc
  goes on once they run side by side again, with a link at each end of the split.

### Build plan (my defaults, unless the user objects)

- Ring cities: the ring is a boulevard in both modes, and no avenue lies inside the ring. Main roads past the ring
  keep their avenues. The ring's own runs leave `FindAvenueRuns` to the ring step.
- The second ring runs outside the ring, 2 tiles out on straight stretches, stepping out further where a tile would
  share an edge with the ring (the diagonals in the drawing), so the median stays 1 tile wide. It follows the ring as
  laid, not the ideal circle. Where it must detour round an obstacle the median widens: gaps of 1 or 2 tiles become
  green strips, wider pockets are left to houses.
- Where the land leaves no room (water, a bridge, the map edge, another town, a house), the second ring ends in an end
  link back to the ring and the ring stays two-way there. Arcs under `AVENUE_MIN` are dropped.
- Directions by right-hand traffic: each carriageway has the median on its drivers' left.
- Each arm crosses the median to the outer ring, a two-way link. More links where both rings run straight, every 6 to
  10 tiles at most, 4 or more from any crossing. A road that meets the ring crosses the median to the inner ring.
- Corner tiles take their one-way from the straight tiles beside them along the ring, and a corner chain that ends at
  a junction stays two-way. So every junction on either ring sits where the ring tiles on both sides of it are
  straight. A road that meets a staircase moves its join to the nearest such tile within 4 tiles along the ring,
  failing that the corners between stay two-way and the step counts them.

### Built

- Built 2026-11-14 in jgrpp 0b079b23e7 (the ring step, `LayRingBoulevards` in `src/worldgen/town_skeleton.cpp`)
  and 13a5bb02c8 (the growth guard, `MakesOneWayJunction` in `src/town_cmd.cpp`).
- JGR's cached state bears out the Engine facts: a corner chain takes one-way only when both ends reach flagged
  straights with no junction between, and a T is a side junction only when the tiles ahead and behind are flagged
  alike.
- Town growth adds no junction that leaves more than 1 corner of a one-way road two-way, counting along the chain as
  JGR's cached state follows it, through stops, bridges and tunnels. A junction on a flagged tile needs flagged
  straights alike on both sides. With no corner spared, growth stayed off the second ring's staircases
  and the seed 11 city stopped at 81% of its target.
- The ring step clears the dead ends a ring way leaves where it ran out to a waypoint and back, so none points into
  the median.
- An arm joins the ring at a straight within 4 places of its aim when one is reachable, else at any ring tile there.
  An arm aimed at a spur the ring dropped aims at the closest kept ring place.
- An arm keeps only its kerb junction when its median tile is taken, its second ring tile is sloped, or it sits within
  2 tiles of an arc's end or a crossing.
- Nine seeds (1 to 8, 11), each ring step 1.1 to 1.9 ms: 1 or 2 rings a map, 1 to 7 arcs, 63 to 241 ring and 69 to
  267 second ring tiles, 1,177 of 2,082 ring tiles (57%) in an arc, 20 arm and 13 cross links. No arc runs all round:
  every ring city meets water or has an open ring. Line tiles without room are mostly water and open ring gaps, plus
  1 to 15 sloped tiles a map.
- 0 stale cached states, 0 dead ends, 0 far side streets, 0 one-way tiles inside a ring and 0 ring junctions off a
  straight. 30 ring tiles in arcs stay two-way over the nine maps (0 to 13 a map), each a corner beside a growth
  junction, spared by the guard.
- Seeds 1, 7 and 11 against the baseline: residents -470, -602 and +18, and every city reaches its target. A seed 1
  valley village far from any ring stops at 584 of 859 (baseline 860, 887 under the strict guard), since the
  generation draws moved.
- A bus test on seed 1's Llano de la Araña: 3 buses on both carriageways, 5,575 moves, 3,123 on one-way tiles, 0
  against a one-way, 76 arrivals.
- Generation on the bench map (seed 42, 1024 map, no sets): "grown in" about 1.6 s and 3.45 s in all before ring
  boulevards, 2.38 to 2.43 s and 4.28 to 4.38 s with them, 1.25 to 1.28 s and 3.10 to 3.16 s since jgrpp 47ae264c57.
- The cause: growth makes more tries, not costlier ones (10.55M `GrowTownInTile` calls against 6.2M). Late in a city's
  growth, failed walks wander the full core inside the ring, which links to the outside only every 6 to 10 tiles.
- 47ae264c57 makes each try cheaper. The town street and main road types are cached per date, since the label scan
  over all 64 types took about 18% of generation on a map without a Street type. `IsRoadAllowedHere` refuses a house
  other than the town's own backyard before its two command tests, which both fail there under `Auto`.
- Seeds 42, 1, 7 and 11 with our sets come out identical: every town line, the roads dump, and every save chunk but
  the version and date ones. Their "grown in" fell from 2.8 to 4.4 s to 2.0 to 3.1 s.
- Diagonal rings (2026-11-19, jgrpp `rings` f19c07521e): the second ring is the ring's octagon grown by 2 in reach
  and 3 in half side (`PlanRing`, `MakeRingPlan`). A place refused for water, a building, another town or a ring place
  beside it that moved to a fallback ends an arc. Other refusals take `FindRingFallbacks`, kept 2 to
  `RING_DETOUR_DEPTH` deep in the ring field, so a detour widens the median. Trees fill depth 1, on a diagonal side
  the tile row between the two piece runs.
- Links come in order: arm links, then an end link at each end of an open arc, which trims the arc to it (an arc with
  none is dropped), then links every 6 to 10 tiles, `AVENUE_END_GAP` or more from any crossing. On a diagonal side a
  link is a straight across the median with a T on each piece run, laid before the ways are set.
- Both carriageways are one way, right-hand, the median on the drivers' left: stock one-way bits on straights,
  `SetRoadHalfPieceWay` on pieces. Junction tiles and the tiles past an arc's end links stay two-way.
- Ten seeds, 13 rings: 35 arcs, 1,402 of 2,404 ring tiles (58%) in an arc against part b's rough 75%, 86 cross, 35 arm
  and 70 end links, 0 broken off, ring joints and the three hill seeds' joints unchanged. Most lost places are beside a
  ring fallback (20 to 91 a ring), then water. The ring step takes 0.5 to 7.6 ms.
- A bus test on seed 1's ring: 10 buses between an arm and stops on both carriageways of two sides, 6 to 23 arrivals
  each, 829 parts sampled on one-way pieces, 0 against the way.
- Part 2d (2026-11-20, jgrpp `rings` 09c8db13d7 to 49780ffca5): seed 11's ring city lost 107k of its
  219k steps where the 1-in-4 random curve at a street end was blocked by a garden hole near the centre, which ended
  the walk. It goes straight on now. Seed 42's port city stopped the same way. A walk onto another town's road turns
  back instead of ending, which had cost seed 1's ring city 85k steps against two villages. Over the ten seeds every
  city reaches its target in 361k steps (part b 369k, part c 679k), the most 49,872 (part b 67,072, part c 219,392).
- The median ends at an end link: tree tiles past its median tile are left to houses. Each ring logs its dead ends
  (a road tile with one way out, bridge heads aside, or an exit nothing across takes up) over the ring, the second
  ring and every link: 0 on 18 rings. Crossings count only junctions, no corners or V tiles.
- A bus test on seed 1's ring: 6 buses between 4 stops on both carriageways, 30,544 parts sampled on one-way pieces,
  0 against the way, through the growth-laid T at 768,811, the outer run's last piece before the corner straight.
- Part 2e (2026-11-20, jgrpp `rings` d61784fea0): beside a ring fallback the second ring keeps its own octagon line,
  refused only for its own reasons, and falls back round the ring's way only where that way reaches or crosses the
  line. The carriageways part there (a split), the gap goes to houses or a green pocket, and a split link at each end
  joins them, a straight to the other carriageway within `SPLIT_LINK_REACH` tiles. Median trees stay where the two run
  side by side.
- Ten seeds: 27 arcs, 1,517 of 2,442 ring tiles (62%) in an arc, 4 splits of 11 to 14 tiles, 7 split links, 101
  cross, 39 arm and 54 end links, 0 dead ends, 0 broken off. Hill
  seeds: 53% to 60%, 6 splits, 12 split links. Every city reaches its target in 304k steps (361k), the most 40,832,
  and seed 22's river town 10 now reaches its 6,516.
- A curve a main road refuses at a street end goes straight on as a blocked one does (c88aaa1fc9); the 13 seeds come
  out the same with it.
- A bus test through seed 4's split (887,568 to 882,573): 6 buses between 4 streets round it, 10,163 parts sampled on
  one-way pieces, both carriageways driven, 0 against the way, 0 stuck.
- Part 2f (2026-11-20, jgrpp `rings2` ca23f0acd1): a split end where no split link fits ends the arc with an end link
  before the split, and a place on or beside a road already there takes no link, since it would be a junction. Split
  and end links count in the link spacing, so a cross link never lands under `AVENUE_LINK_GAP_MIN` tiles from one.
  A way or link that breaks when laid takes its whole arc back to the tiles, pieces and road type it found, so no stub
  or one-way spur stays, and the arc's end links go with it.
- Ten seeds: 28 arcs, 1,481 of 2,442 ring tiles (61%) in an arc, 3 splits, 6 split links, 0 split ends without a link,
  56 end links, link pairs under 6 tiles apart 25 to 12, 0 dead ends, 0 broken off. Hill seeds: 11 arcs, 552 of 938,
  3 splits, 6 split links, close pairs 6 to 3. The pairs left are arm links, streets crossing the ring where growth laid
  them. Every city reaches its target in 992k steps (1,019k), grown in 26.0 s (26.0).
- A bus test through seed 4's split: 6 buses, 25,138 parts sampled on one-way pieces, both carriageways driven, 0
  against the way, 0 stuck.
- Part 2g (2026-11-20, jgrpp `rings3` ea002e252b): an arc lays all or nothing. Every write of the arc (pieces, bridges,
  each tile's road bits, fallback ways, end links) is tested by the commands the lay runs before the first one, and an
  arc with a refusal is not laid (`arcs not laid` in the log). A break only the lay can show, a joint against a tile
  the same arc wrote, restores whole tiles and their 4 neighbours (`TileSnapshot`). No ring place, fallback or link
  takes a tile of another ring's one-way carriageway. A link may land beside a road that runs plain straight along
  the ring. End links count once their arc is whole.
- Ten seeds and hill seeds come out as in part 2f, the lay test refusing nothing: 28 and 11 arcs, 56 and 22 end
  links, 0 dead ends, 0 broken, 0 not laid. A forced break on seed 42 took its arc back to the ring's own pieces with
  0 dead ends, and laying a boulevard twice changed 0 one-way tiles. The bus test drove 25,050 parts on one-way pieces,
  0 against the way, 0 stuck.
