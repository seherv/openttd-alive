# Diagonal roads

Roads that run at 45° across the map grid, as diagonal rail and our diagonal runways do. On screen such a road runs
level or upright, not along the tile edges. Raised during the straight town roads talk
([roads-town-streets.md](roads-town-streets.md) Straight runs), whose directions wait on this one.

## Raised (user, 2026-11-17)

- "i think this requires a higher level of discussion actually. if the terrain, the rails and the airport runways allow
  diagonal lines, why do the roads not allow them? i'm very tempted to create them now".

## Why roads have none today

- A road tile holds up to 4 half pieces, from the tile's centre to each edge. A road vehicle drives a lane along each
  piece and takes a curve on a corner tile. Rail has 6 pieces, 4 of them half-tile diagonals, so a rail line can run
  straight at 45°. Stock OpenTTD and JGR never added diagonal road pieces.
- A staircase of corners links the same tile edges as a diagonal rail line, and the engine already maps each road corner
  to a diagonal rail track (`_road_trackbits`, road_cmd.cpp), so the road pathfinder reads a staircase as a diagonal.
  Only the look and the drive differ: a curve each tile, each one slowing the vehicle.
- A vehicle on a diagonal already pays more per step (`GetAdvanceDistance`, 256 against 192), so it keeps its speed on
  screen without new code.
- Our airports lay diagonal runways and taxiways on half-tile tracks, one piece a tile, with an autorail drag and art
  ([airports-diagonal.md](../airports-diagonal.md)).

## Attack

- Simpler: straighter generation alone (direction C) cuts the curves buses brake for, with no art, no new driving and
  nothing for our own systems to learn. Diagonals cost art for every road look, new drive paths, the end pieces, a road
  tool drag and checks in walkers, the census and the vehicle sets.
- A junction on a diagonal breaks it. A side street needs a third road bit on the tile, which makes it a junction drawn
  square, so a diagonal avenue with side streets jogs at each one.
- One diagonal a tile. Two corners on one tile set all 4 bits, the same as a crossroads, so parallel diagonals in one
  tile (a diagonal dual carriageway or motorway) need a map bit of their own.
- Width: the projection draws a level band thinner than a slanted one, so a diagonal as wide as a straight road shows
  about 80% as thick on screen. One that only joins the straight's edge points shows 56%, so the full-width diagonal
  needs end pieces that narrow to meet a straight.
- Houses stay square to the grid, so along a diagonal they stand in a sawtooth with a grass wedge on each tile.
- A vehicle that enters a corner tile and then sees the next tile rebuilt must move the same way on every client, so
  the path is read from the map each step, never cached.
- Vehicles show their turn views along the whole diagonal, where today those flash by in a curve. Our sets' turn views
  need a check at game scale.

## Directions

- Preview shown to the user: today and A side by side at game scale, the same small town on both, with a staircase
  main road, a jog of two corners, a T junction and a lone corner. Drawn by a sketch script, not game art.

```
Today, a staircase of curves       A and B, one diagonal
#                                  \
##                                  \
 ##                                  \
  ##                                  \
   ##                                  \
    #                                   \
```

- A, from the corners already on the map, the way Simutrans turns a staircase of road into a diagonal. A run of 2 or
  more corners that alternate tile by tile draws and drives as one straight diagonal on the half tile it crosses, as wide as a straight road, with pavement
  along it and grass on the other half. Its end pieces narrow to meet a straight or a junction with a 45° bend. A lone
  corner and a U of two corners keep today's curves. No new map data and no save change. Every staircase on today's
  maps turns diagonal at once, rings and riverside main roads included.
  - Driving: a drive path along the diagonal in the right-hand lane, no curve slowdown inside a run, and a 45° bend at
    each end that costs less than a curve.
  - Road tool: a diagonal drag that lays a staircase, as autorail does.
  - Generation: rings, waterfronts and angled main roads lay one-tile staircases on their slanted stretches, so they
    come out as diagonals. The Straight runs directions shrink to growth and joins.
  - Junctions on a diagonal jog, until a later step draws them as their own pieces.
- B, diagonal pieces of their own, as rail has: a map bit marks a diagonal, laid by an autorail drag. Two can share a
  tile, so diagonal dual carriageways, motorways and crossings become possible, and junctions on a diagonal get their
  own pieces. Old staircases stay zigzags until rebuilt. Costs a save version and a check in every reader of road bits.
  B's extras can come on top of A later.
- C, no diagonals: straighten the generators as in the Straight runs directions. Corners stay.
- My pick was A, since it reaches every jagged road on today's maps with no save change.

## Picked (user, 2026-11-17)

- "i am willing to create entirely new saves so b is my option for now". B, diagonal pieces of their own with a map
  bit. Today's maps keep their staircases, and new games lay diagonals.
- Built by its own session (Diagonal roads), apart from the company vans work, since it is much bigger.
- The faster vehicles branch `speedprobe` changes how far a road vehicle moves a tick and merges after `drivers`, so
  the driving builds on it.

## Look feedback (user, 2026-11-19)

- On the step 1 and 2 screenshots: "the road foundations look nice and similar to the game, i dont' like the
  "sidealks" you drew around them. also the transitions between diagonal and axis aligned asre waay to sharp and roads
  all have smooth curves. i'd try to make the transition less sharp at the edges of the junctions".
- Then, on reading that as no pavements anywhere: "no no the sidewalks make sense when sidewalks exist. but you showed
  me a counry road, then a diagnoal road with sidewalks, then a country road again. what i want is consistency, not
  deleting all sidewalks".
- So the road surface stays resampled from the base set's straight road, a piece's pavements follow the roadside as a
  straight road's do, and the ends curve (Map, below).
- On the first curved mockup, whose joins were kinks with a round fill: "the transition looks so unnatural, like tiny
  cutoff roundabouts".
- A bend cannot stay inside one piece. A piece's diagonal heading points straight at the midpoint of its square end, so
  any curve there is an S, which still reads as a kink at game scale. A smooth bend crosses the joint, half in the piece
  and half in the tile beside it.
- Picked, on a picture of the S beside the bend across the joint: "the right one is what i had in mind yeah. i don't
  mind extra asserts to mak ethis fit, like we already did in the motorways. and if something is literally impossible
  to make fit (like weird complicated cases with slopes), i'd rather have the old straight version than the kinked
  one". So extra sprites are fine, and where the bend cannot fit the piece runs straight to the edge, never an S.
- On a run ending square at a zebra, whose inner kerb turns 45 degrees at the edge: "i'd rather lose some upper
  sidewalk than have kinks". So a zebra's straight takes the bend, its stripes and signs clear of it.
- On the diagonal ring sketch, asked whether a paved diagonal beside grass keeps its paved triangles or paves a strip
  along the kerb: "the strip, i don't like the triangles". So a piece tile's pavement is a strip (Build plan).

## Junctions (step 4, 2026-11-19)

The decisions are in [diagonal-junctions.md](diagonal-junctions.md).

## One-way runs (diagonal rings part 1, 2026-11-19)

- A lone piece run goes one way as a straight does, so a diagonal ring's carriageways can
  ([diagonal-rings.md](diagonal-rings.md) Picked). The code is in [roads-diagonal-oneway.md](../roads-diagonal-oneway.md).
- Each tile holds one way, a V tile included: a ring turns a corner there, so its two pieces are one run. Only a drag
  along the V's upper or lower piece toggles it, so dragging each side of a ring once sets every corner once. Toggling
  on both drags would set and clear each corner in turn, and a drag that only sets would leave no way to turn a run
  round but taking it up.
- Two one-way runs crossing, as a ring's carriageway across a boulevard's, hold no way on the crossing tiles, as a stock
  crossroads of two one-way straights: each run stays one way through it.
- A pair already runs one way on each side, so a one-way drag over it is refused.
- A junction follows the straights' rule: refused on a one-way run unless a town owns it, as a town owns its pieces
  the way it owns its straights. Unlike a straight's junction tile, a piece's keeps its way, so a vehicle from the side
  road turns only the run's way. On a T the branch stays two-way, so traffic can both join and leave the run there.
- The arrows are the stock one-way straight's, turned onto the piece: an arrow in each lane, the centre dashes kept.

## Build plan (2026-11-17)

Steps 1 to 4 are built and merged into `peeps` (2026-11-19, `XSLFI_PEEPS` 99, step 4 with no save change), their
code described in [roads-diagonal.md](../roads-diagonal.md) and
[roads-diagonal-junctions.md](../roads-diagonal-junctions.md). Rings on diagonals
([diagonal-rings.md](diagonal-rings.md)) come next, ahead of step 5.

- Map: one diagonal mask per tile, m8 bits 0..3 of a normal road tile (`TRACK_BIT_UPPER` and the other half-tile
  tracks, shifted down 2), free on every normal road tile and zeroed by `MakeRoadNormal`. Road and tram share it, since
  the shape is the tile's.
- The road bits keep the two edges each piece meets, so code that reads road bits sees a corner, or a crossroads for a
  parallel pair, and towns, the census and neighbour joins keep working. Code that must tell a piece from a corner
  reads the mask: drawing, driving, the track status, building, and our junction systems.
- A piece draws its tile's roadside as a straight road tile does. In the country it is road surface on grass. In town
  it has a pavement along each kerb as wide as a straight's, the rest of the tile grass, with street lights or trees
  on the pavement where the roadside has them (user, 2026-11-19). A
  parallel pair (upper and lower, or left and right) makes a dual carriageway, and its median down the tile's middle is
  grass or pavement by the same roadside.
- Ends curve as road corners do. A piece's centreline runs between the midpoints of the two edges it meets, and an end
  that runs on into the next piece of its line keeps the diagonal heading. A piece where neither end runs on is a stock
  corner. Where a run meets a flat plain straight road, or turns at a right angle into another run, the bend spreads
  across the joint, half in each tile at the road's full width, so that straight tile draws and drives a bent half.
  Where the bend cannot fit (a junction, a slope, a bridge, a stop, a level crossing), the piece runs straight to the
  edge. At an open end it stops square across the run short of the edge, as a stock dead end, so it never kinks. A
  zebra's straight takes the bend. Drawing and driving read the one rule.
- Track status: a tile with a mask gives only its pieces' tracks, so a parallel pair never offers the X, Y or corner
  turns a crossroads would.
- Tool: the road toolbar mirrors the rail toolbar (user, 2026-11-17: "just make the autoroad/autoplace buttons as
  close to rails as possible"). Road N-S, Road X, Road E-W, Road Y and Autoroad in rail's order and with rail's
  hotkeys. N-S and E-W lay diagonal runs as rail's NS and EW do. Autoroad drags like autorail (`HT_RAIL`,
  `VPM_RAILDIRS`) and keeps road's half-tile ends on X and Y drags, which make dead ends and stubs.

Steps, each a fresh build:
1. Pieces on the map: the mask and its setters with walk zone marks, build and remove commands walking the run as rail
   does, bulldozing, the toolbar button, the track status, a code-drawn sketch of the half-tile look, save version 99.
   A tile holds diagonal pieces only, in Street and Road, on flat land or a half that is level, or on a levelled
   foundation. Vehicles drive the old corner path across a piece until step 2.
2. Driving: a drive path along each piece in each lane, set as far apart as the half tile allows, no curve slowdown and
   no pathfinder curve penalty on a piece, a 45° bend where a piece meets a straight road, and a turn back at an open end.
   A pair is a dual carriageway, so each of its pieces carries one way in two lanes, the way on the driver's right. At a
   carriageway's open end a vehicle turns across the median onto the other one, so nothing waits there.
   The step 2 follow-ups (the open-end U-turn, braking at a right angle) and the drive paths along curved ends go in
   with step 3's wiring.
3. Look: the base set's straight road resampled along each end shape of the curve rule, in each roadside a piece tile
   can have (grass, paved, street lights, trees), the pair's median, snow where straight roads draw it, and Seedream
   toolbar icons. A carriageway's lane line stays dashed, since Continental roads mark lanes and centre lines alike.
   Wired in two parts: first the roadsides, the straight ends and the step 2 follow-ups, then the bend across the
   joint with the straight tile's bent halves, in art and drive paths.
4. Junctions on a diagonal: a side street meeting it, a straight road crossing it, two diagonals crossing, with drive
   paths and art.
5. Our systems on a piece, a straight tile's bent half and a junction's halves: walkers and walk zones, the road runs
   census, vans, lights and crosswalks at its junctions, and old centre cobbles
   ([old-centre-cobbles.md](old-centre-cobbles.md)). An old centre changes only how pieces, bent halves, junctions and
   their crosswalks draw, never the crosswalk layout walkers and lights read.
   Split into parts (2026-11-19, from a map of the code), each a fresh build in this order:
   - 5a: the road runs census counts a piece run as its own run, and bays, yards, stop building, district joins and
     the old centre zone stop reading a pair as a crossroads. Code only.
     Built (2026-11-19): the census prints a `diagonal:` line per class and no longer reads a piece run as corners and
     stairs, a drive-through stop refuses a piece tile, zone fronts and road runs read a piece's own edges, and a
     district main road walk crosses a pair on one carriageway. Town growth and its main road search read a pair per
     carriageway since step 6 part 2.
   - 5b: vans halt and turn on a piece run as on a straight street, so a home beside a diagonal gets its pick-up there.
     Built (2026-11-20): a van halts on a lone run or a pair at its drive path's middle and turns at its stop on a
     two-way run by the piece's turn back, never on a pair or a one-way run. Junction tiles with pieces stay no stop.
   - 5c: walkers along a diagonal. Walk zones read pieces and bent halves, and figures keep to the diagonal kerb.
     Built (2026-11-20): lone pieces, bent halves and junction tiles already read right, and a paved pair's median
     became no walk. Figures and festival crowds keep to a piece's kerb.
   - 5d: crosswalks, zebras and lights where a diagonal meets a road, placed on every arm as a straight junction's are,
     the stock zebra laid across a diagonal arm. Walkers cross a diagonal there once it is in, and nowhere else.
     Built (2026-11-20): a walk along a run takes 3 half tiles a tile, about 6% over its length, where it took 4.
     Peep bench unchanged (2.30 against 2.27 times stock). A run's open end stops square 5.5 units back from the
     edge with a kerb across, and a lone one-way piece draws its arrows on the stock corner it draws. Crosswalks round the joint
     built (2026-11-20): every arm of a junction with pieces takes one just past the corner's fillet, a diagonal arm's
     drawn level or upright on screen with the stock bars, and walkers cross there. Zebras and lights built
     (2026-11-22): every arm holds its traffic at one line before its crosswalk, and a vehicle goes in only for a move
     no other crosses, with room past the junction ([road-lights-room.md](../road-lights-room.md) Traffic lights, continued).
     Decided (user, 2026-11-20): a plain straight beyond a mixed tile's piece takes the stock crosswalk past the
     bend, 5.6 to 8.6 units in, and a zebra there takes the same spot.
   - 5e: cobbles on pieces, bent halves and piece junctions, after 5d, since both cut the same joint scenes. Built
     in game (2026-11-22, [old-centre-cobbles.md](old-centre-cobbles.md) The engine step), its setts cut from a
     Seedream pull of `guide_diagonal.png` (same page, The diagonal cut).
6. Towns: generation lays diagonals on rings, waterfronts and angled main roads with their junctions, growth extends
   them and grows side streets off them, and the Straight runs directions ([roads-town-streets.md](roads-town-streets.md))
   are picked again.
   - Decided (user, 2026-11-22): a side street off a diagonal ends on the 90° stub, a V tile whose second piece sits
     square to the run and bends into the street's straight. A crossing stays 45°, two mixed tiles. Staircases go:
     "we have diagonals for a reason and to stop zigzagging we should use them", so waterfronts, valley streets and
     angled main roads to neighbours lay diagonal runs instead of one-tile treads.
   - Built, part 1 (generation, 2026-11-22): every main road the skeleton lays is straightened into straights and
     piece runs, a 45° stretch as one run and a near 45° one as a straight and a run with one bend. A road ending on a
     run as a T becomes the stub once ring links are laid, except where a link carried it on into a crossing or the
     T sits on the run's last piece (the stub's joint would face a plain straight, which no V tile draws). On the ten
     ring seeds short-run corners on main roads fell from 2714 to 774, rings came out the same, 0 to 6 stubs a map, and
     only island villages end under target, as before. Code: [roads-diagonal-rings.md](../roads-diagonal-rings.md)
     Shape ways. Part 2 is growth.
   - Built, part 2 (growth, 2026-11-22): growth reads a piece tile's exits per piece. A street at a run's open end
     lays the next piece 3 times in 4. A side street leaves a lone run piece by the stub. A street that reaches a
     run's side joins it there, else 45°. A street about to turn back right after its last turn lays its one-tile
     stair as a run of pieces on the same edges. One that turns back two tiles after a turn goes straight on.
     Joins stay grid. On the ten seeds grown to twice their houses: street diagonal runs 0 to 1382, street corners
     per 100 street tiles 12.2 to 10.8, stairs 4.2 to 2.8, staircases' share of short-run street corners 49% to 38%,
     houses grown +1.3%, towns under target 16 to 12 (island villages and towns at 93-99%), no street dead-ending at a
     piece. The stairs left come from joins and from stairs with no plot beside, which a join lays. Code:
     [peeps-towns.md](../peeps-towns.md).
   - Built, part 3 (main road stairs, 2026-11-22): Straighten lets a run cost more by what a shape way charges for
     the stair's corners. Ring arms straighten too, and a main road that grows a one-tile stair lays it as pieces.
     On the ten seeds, stair corners on main roads fell from 245 to 76 (the seed 3 coast stair is one run). Part 5
     cuts those left to 1. Code: [roads-diagonal-rings.md](../roads-diagonal-rings.md)
     Shape ways and [peeps-towns.md](../peeps-towns.md).
   - Built, part 4 (ring band, 2026-11-27): a straightened run turns no grid corner in a ring's band, which reaches 3
     tiles off the ring, and a search charges one more step for each step from one band tile to the next, so a road
     crosses the band rather than run beside the ring where the median and second ring go. On the ten seeds, steps
     along the band fell from 20 to 6 (all 6 on one road 3 tiles inside a ring, clear of the median), main road stairs
     96 to 93, towns under target 4 to 3, road time +1%. Code: [roads-diagonal-rings.md](../roads-diagonal-rings.md).
   - Built, part 5 (stairs left on main roads, 2026-11-27). Ways that start from or end on a plain road end carry
     that road on when straightened, so where two ways meet a run replaces the lane shift. A shape road to an area
     aim ends on its straight. Growth makes no main road stair, by the census's own walk (a corner turning back
     within 2 tiles, `road_stair.cpp`) on planned bits. A street bit that would make one is refused, and a main road
     step that would leave one is refused unless it is laid as a run. A skeleton way turns on no roadless tile where
     it would make one, reading its last tiles and the tile it turns onto as laid. Each found skeleton way is then
     tested as laid. If it leaves a main road stair, the search runs again with that tile kept off, at most 2 times.
     A way meant to join a road end searches again for that end only, entered end-on, so the end is never left as a
     stub. If every search still leaves a stair, the first way is laid, since a missing main road costs more. The
     skeleton lays no piece where a road meets its open side. A promenade walk lays no arm into a piece's side.
   - Seeds 1 to 10 leave 1 main road stair, on seed 7, where a way to the next town starts on its founding street.
     That street is a Z with houses on every side, so any way out makes one of its corners main. Seed 25 keeps one
     where a way joins a road end whose only end-on way in turns on the tile in front of it.
   - Growth rules move later towns, so they are judged on totals over seeds 1 to 30. A number counts as worse only
     past 2 x sqrt(2) standard errors of the base's seed mean. Over 30 seeds, against the base before all rounds,
     main road stair corners fell 168 to 3, towns 1948 alike, under target 9, houses -0.1%, main road tiles -0.1%,
     joined neighbour pairs 1952 to 1957 of 2050. Main dead ends per 100 0.94 to 1.01, street dead ends 0.30 to 0.29,
     street corners per 100 10.88 to 10.92, street stairs 2.61 to 2.59, street diagonal runs -5.5% and all diagonal
     runs -2.3%, all inside the floors. Boulevard, stub and piece dead ends, plain pieces and band corners stay 0.
     Road time +4.7% against the merged head and +4.4% more for the way test (interleaved A/B on seeds 1 to 10). Code:
     [peeps-towns.md](../peeps-towns.md) and [roads-diagonal-rings.md](../roads-diagonal-rings.md) Shape ways.
7. Later: diagonal motorways as dual carriageways, trams, steeper slopes on half-tile foundations, a piece ending at a
   bridge or tunnel.
   - Diagonal motorways, raised by the user 2026-11-19 ("oh god i just realized.... what about motorways"). Each side
     is a one-way lone piece run, so the rings' one-way runs carry the driving. New work is the motorway look on
     pieces (dark asphalt, guardrails, shoulders, arrows), ramps, merges and gantries on a diagonal, and the median.
     On a straight the sides sit on neighbouring tiles, while on a diagonal they share a tile as a pair (2 units of
     strip) or run a tile row apart (14 units), so the median changes width at each bend. Order agreed (user,
     2026-11-19: "that order works"): after step 5, a first cut with stretches and bends only and interchanges on
     straights. Both median layouts stay (user, 2026-11-26), the second side's tiles pick a pair or a tile row apart,
     so no drag lays both sides and no layout is the default.
   - Built, first cut engine (2026-11-22): motorway lays pieces, each side a one-way run laid on its own. Both median
     layouts build, and the second side's tiles pick one. Ramps, slips, merges, gantries, junctions, stops, depots,
     bridges, tunnels, level crossings and tram are refused on a diagonal, each with its own text, whichever is built
     first (2026-11-26), and a joint keeps a bend's clearances. Code:
     [roads-diagonal-motorway.md](../roads-diagonal-motorway.md).
   - Built, look (2026-11-26): pieces draw the straight motorway's look cut from its art, bend into the straight at
     each joint, and carry the shoulder and rail over sloped neighbours and past foundations. A one-tile straight bent
     into at both ends and a sloped joint straight are refused.
   - Built, look finish (2026-11-29): one cross-section, end-on upright rails, even dashes, caps on the tile
     diagonal ([roads-diagonal-motorway-look.md](../roads-diagonal-motorway-look.md)). Left in TODO.md: lone pieces,
     the straight's dead end.
