# Diagonal road rings

Code reference for how towns lay diagonal piece rings, split from [roads-diagonal.md](roads-diagonal.md). Read before
changing `town_skeleton.cpp`'s ring code or the way finder's meeting with pieces. The design is in
[design/diagonal-rings.md](design/diagonal-rings.md).

## Town rings

- `LayRing` (`town_skeleton.cpp`) plans a city's ring as an octagon (`RingShape`, `PlanRing`) and lays its pieces one
  tile at a time through `CmdBuildDiagonalRoad`, as the town during generation. `PickRingPlan` tests about 150
  candidate octagons and keeps the one with the fewest refused places per place, each stretch of them costing 4 more.
  A stretch of refused places falls back to `FindShapeWay` from the last laid place to the next
  ([design/diagonal-rings.md](design/diagonal-rings.md)). Every fallback is found before anything is laid, kept off
  the planned places that build and off the other fallbacks. A stretch with no way, or whose way has a stretch under
  `RING_STRETCH_MIN` tiles between two turns, grows a place at each end and tries again, the latter for
  `RING_GROW_ROUNDS` rounds, a grid corner on a piece run's end counted as short, and the round with every way found
  and the fewest short stretches is laid
  (`FindRingFallbacks`). A lone place that builds between two refused stretches joins one fallback over both, since
  neither search would price both its joints. The log at level 2 counts each refusal's cause.
- `FindShapeWay` searches per tile by step in, step out, form (straight, piece or grid corner) and the stretch so far.
  `RingJoint` allows a run going on, a run spreading into a straight and a straight bending into a run, each bend at
  `RING_BEND_COST`, and a grid corner at `RING_CORNER_COST`, twice that on a run's end. A turn after a stretch under
  `RING_STRETCH_MIN` pays `RING_SHORT_COST` per missing tile, the ring beyond both ends counted, and a way going on
  straight into its goal joins the ring's stretch past it (`GoalShortTiles`). Each piece is tested
  as the town lays it. Bridges land on plain road. No V corner: two bends round a straight turn as gently.
  `LayRingWay` lays the way in order through `LayWay`, each piece as the way reaches it, so nothing past a break is
  laid.
- At level 2 the log lists each ring's joints from the laid tiles (`LogRingJoints`: turns, grid corners, S bends, lane
  shifts, shortest stretch) and each fallback grid corner with its cause (`LogRingCorners`: bridge, ring end, gap or
  the refusal). Level 3 lists each fallback's hops.
- `LayRingBoulevard` plans the second ring as the octagon 2 tiles out with half sides 1 longer and lays its arcs with
  `LayRingWay`. A diagonal side's rows from the ring outward: the two piece rows of the ring, the median row, the two
  piece rows of the second ring. A link there is a straight across the median, a T on each run (`TakesRingLink`,
  `LayRingLink`), and an end link turns the second ring's last place into that straight, where the median ends
  (`past_end_link`). Beside a ring fallback the second ring keeps its line and falls back only round the ring's way
  where it reaches the line, so the carriageways part (a split): the median there goes to pockets, and a split link
  within `SPLIT_LINK_REACH` joins each end. A split end with no link ends the arc with an end link before it. Split
  and end links count in the `AVENUE_LINK_GAP_MIN` spacing, and no link lands on or beside a road already there. Each
  arc's writes are tested whole before its first (`ArcWrites`), and a break only the lay shows restores the noted
  tiles and neighbours (`TileSnapshot`). No ring tile takes another ring's one-way tile (`CarriesOneWay`). Ring arms aim at the closest ring tile off a bridge. The log at level 2 counts arcs, ring tiles in
  an arc, splits, refusals by cause and dead ends (`FindRoadDeadEnds`), level 3 each link.
- `FindShapedWay` searches again, up to 4 times, without a tile where the found way's own junction breaks the shape
  rule. Ring fallbacks and ring arms use it.
- The way finder meets a piece square on: onto a lone flat piece through its open side, to end as a T or go on straight
  across the run as a crossing (`StepsOntoPiece`), only where the junction's shape holds (`TakesPieceJunction`). It
  never turns on a piece tile (`TurnsOn`).

## Shape ways

- `FindShapeWay` serves rings and main roads. `ShapeWayEnds` fixes each end's step, `DiagDirection::Invalid` for any.
  `open_goal` makes the goal pay its step as open land and refuses a grid corner there, and `cap` ends a search that
  cannot come in under it. The ring callers pass neither.
- `Straighten` keeps `FindWay`'s way and replaces each stretch, longest first, with `ShapeRun`: the finder in the box
  between two hops (margin 1), at most 130% of the stretch's step cost plus 3 steps (`STRAIGHT_PERCENT`,
  `STRAIGHT_SLACK`), never through a tile the way holds (`RevisitsWay`). Its ends carry the straight already laid
  behind the start (`StraightBehind`) and the old way's straight ahead of the goal, so a turn back within
  `RING_STRETCH_MIN` tiles of a stretch's end pays `RING_SHORT_COST` there too. Roads between towns, ring arms and every
  `LayShapeRoad` (waterfronts, level streets, river crossings) straighten. It costs about 0.5 s of a 1024 map's
  generation.
- Stairs: `StairCredit` adds to the cap what each stair corner inside the stretch (one after a stretch shorter than
  `RING_STRETCH_MIN`) is charged as a `RingJoint`, so a run of pieces beats a stair while a lone corner between long
  straights still has to win on steps. No run ends 1 or 2 hops before a stair corner, since the next run would start
  there mid-turn and keep the stair, so a stair longer than `STRAIGHT_REACH` stretches the reach to its end. No run
  lays a piece in `_ring_band`, where the median and second ring go (`PiecesInRingBand`), or turns a grid corner
  there (`BendsInRingBand`).
- Joints: a way that starts from or ends on a plain road end (one road bit, no piece, `RoadEndOn`) carries that road
  on. `StairCredit` counts the road beyond the end, a turn at the end is credited as a grid corner, and the first run
  starts as that road coming in, so a one-tile lane shift where two ways meet is a stair a run replaces. A way that
  runs back along the road it leaves or comes in on has no joint there.
- A way turns on no roadless tile where the census would count a main road stair (`FindWay`, `turn_makes_stair`),
  with its last 2 tiles and the tile it turns onto read as laid, so a road end it leaves or meets counts. The start
  tile's own first step and the goal two tiles past the last turn are not tested. The walk is skipped when no road or
  own turn is in reach, which keeps road time within 5%. It prunes the search only. A state keys on tile and heading,
  so a found way can still carry a refused stair.
- Each found way is tested as laid (`FindStairlessWay`, `WayStairTiles` on `PlannedWayBits`) for a new staircase with
  a corner on a main road, or a street staircase whose corner the way makes main, as `MainStepMakesStair` reads a
  step. If the test finds one, the search runs again with that tile kept off, the goal's last step kept off in place
  of the goal. When both corners are on the way, the one whose search finds a way with no stair is kept off, else the
  one whose search finds the shorter way.
- A way whose first goal is a plain road end (`RoadEndOn`) it came into from the side searches again for that end
  only, entered end-on, its guess aimed at the end (`WayRequest::end_on`). The end is joined, never left as a main
  road stub. The tile in front of the end is never kept off, since every end-on way passes it. If that tile refuses
  the step in, the goal stays as it was.
- On 30 seeds no way needed more than 2 searches again, so `STAIR_RETRIES` is 2. If every search still leaves a
  stair, the first way is laid, since a missing main road costs joined towns and leaves dead ends. Shape ways,
  ring arms and ways between towns go through it. Ring fill ways do not, since they are found before their ring is
  laid, so the test would read the map without the ring.
- A piece is laid in a shape way or ring only when no road meets its free side (`RoadMeetsPieceSide`), since that
  road would dead-end at the piece.
- A shape road to an area aim (`LayShapeRoad` with slack) ends on its straight: `EndOnStraight` cuts the open-land
  hops past its last grid corner when fewer than `RING_STRETCH_MIN`, keeping at least 2 hops before the corner.
- Ring band: `_ring_band` holds the tiles up to `RING_BAND_REACH` 3 off a ring, the median, the second ring and the
  tile beside it. A search pays `RING_BAND_TURN_COST` for a turn there and `RING_BAND_STEP_COST` for a step from one
  band tile to another, so a found way crosses the band rather than run along it. Level 1 logs the corners and steps
  along the band left before the boulevards (`LogRingBandRoads`).
- `LayWay` lays each hop's piece through `LayHopPiece`, plain road where one is refused. A way whose last hop enters a
  lone piece by its open side, a 45° T, is noted in `_run_tees`. After the boulevards `LayTeeStubs` turns each into the
  90° stub: `CmdRemoveLongRoad` takes the mixed tile's straight, then a piece square to the run makes the V tile, and
  a `TileSnapshot` restores it if either fails. A T stays 45° with a junction across its joint (a crossing), on the
  run's last piece, or with its street coming off a piece, which the stub would fold back. Level 1 logs the counts and
  level 2 each stub. `RunStubPiece` picks the stub piece for both this and town growth's side streets
  ([peeps-towns.md](peeps-towns.md)).
