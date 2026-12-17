# Diagonal rings

Town rings laid as straights plus diagonal road pieces instead of staircases. Part of step 6 of
[diagonal-roads.md](diagonal-roads.md), proposed to come right after step 4. The ring and its boulevard are in
[avenues.md](avenues.md) Ring boulevards.

## Raised (user, 2026-11-19)

- "oh man i hope the ring genration improves deastrically with diagonals. i believe we had some crufty code for the
  zigzag rings, you could start simlifying that too".

## What diagonals change in the ring code (mapped 2026-11-19)

- Only about 60 to 100 of the ring's roughly 1,100 lines in `town_skeleton.cpp` existed because a ring was a
  staircase, and part 2c removed them but `RING_BAND_TURN_COST` (Order): `IsRingJoinSpot` (a join only on a flat
  straight of five), `RingJoinCost` and `RING_JOIN_COST`, `RING_BAND_TURN_COST`, the join retry within
  `RING_ARM_REACH` places, the off-straight counters, and the ring's share of the staircase counts in
  `peep_roadruns_console.cpp`.
- About 380 lines are a grid model that needs rewriting, not deleting: `LayRing` needs a way finder that lays
  straights plus diagonals, `CloseRing` and `PeelRingSpurs` must accept a diagonal step, `_ring_slot` holds one ring
  place a tile, `MakeRingField`'s flood seals a ring of whole tiles, and `TraceOuterLine` traced the second ring by
  edge-sharing tiles, replaced in part 2c by the outer octagon.
- The rest, about 1,000 lines, is the boulevard itself (arcs, links, end links, pockets, detours round water and
  houses, the median) and stays, with small edits.
- So diagonals mostly change how a ring looks, and remove the rules that kept junctions off staircases. The code
  stays about as big.

## Constraints

- Every ring city's ring is a boulevard (avenues.md Build plan), so diagonal rings mean diagonal boulevards.
- Three median widths, kerb to kerb in units of a 16-unit tile, against 23 for today's straight boulevard:
  - A pair on one tile: a 2-unit strip. It already drives as a one-way dual carriageway with its median drawn
    ([roads-diagonal-driving.md](../roads-diagonal-driving.md)), but its links and the arms crossing it need
    junctions on a pair, which step 4 refuses.
  - Two diagonals two tile rows apart: 14 units, the piece tiles' roadsides between them.
  - Two diagonals with a whole tile row between them: 25 units, with room for tree tiles as today.
  - The two wider ones link with step 4's diagonal T and crossroads, and each carriageway is a lone piece run, which
    goes one way since part 1 below.

## Sketch (2026-11-19)

- Laid in game on the 4a build, three rings of radius 14 with four arms, each with grass and with paved roadsides:
  today's staircase boulevard with its tree median, the same tile layout with diagonal sides (the outer ring 2 tiles out
  and 1 more along, so a whole tile row of trees stays between), and the diagonal pair (outer ring 1 tile out).
- The diagonal rings read as smooth octagons where today's sides zigzag. The tree median keeps today's look on every
  side. The pair reads as one wide road with a thin strip, and its straight sides are two roads on adjacent tiles.
- On paved roadside each diagonal tile's free half was paved, so where grass met a diagonal the pavement edge was a
  sawtooth.

## Picked (user, 2026-11-19)

- Median: "yeah tree median". Each carriageway is a lone piece run, with a whole tile row of trees between them as on
  today's straight boulevard. It needs one-way on a lone piece run, and junctions on a one-way diagonal, which step 4
  refuses.
- Paved roadside: "the strip, i don't like the triangles", recorded in [diagonal-roads.md](diagonal-roads.md) Look
  feedback.
- Order, asked "does it matter? not being facetious, legit curious": not for the end result. Rings first shows the
  change sooner and gives step 5 real towns full of diagonals to test on. Until step 5 our walkers, crosswalks, lights
  and road census do not handle diagonals, which only shows if a play freeze falls between the two. My pick: rings
  right after step 4.

## Order

- After step 4 merges, one build lays rings and boulevards on diagonals with the tree median, adds one-way on a lone
  piece run and junctions on a one-way diagonal, and deletes the staircase-only code. Slopes a piece refuses, water
  edges and bridges keep a grid corner, laid by the ring's own way finder. Step 5 follows.
- Part 1 merged (2026-11-19, b269c6741f): one-way on a lone piece run and junctions on a one-way diagonal, as
  [roads-diagonal-oneway.md](../roads-diagonal-oneway.md) says. Two one-way runs crossing hold no way on the crossing.
- Part 2a built (2026-11-19, branch `rings`): a city's ring is an octagon of four straights and four piece runs, half
  side about R / (1 + sqrt 2). A stretch that refuses falls back to the way finder, planned before anything is laid.
  Arms join any ring tile near their aim. Rings with piece tiles skip their boulevard until part 2b.
- Part 2a2 (2026-11-19): the ring takes the candidate octagon that builds best, its centre and reach moved up to 2
  tiles and each side then 1 in or out. Water causes 81% of the regular octagon's refusals over 10 seeds, slopes 14%,
  so no levelling. A run of fewer than 3 pieces beside a fallback falls back too, since its piece end bends the way
  into a jog, and a fallback turning back on the planned stretch grows it first. 13 of 13 rings close (12 before),
  0 roads broken off. Dropping a whole diagonal side at any gap was tried and cost too many sides.
- Part 2a3 (2026-11-19): a fallback's staircase of 3 or more tiles is laid as a piece run on the same tiles, 3 to 11
  pieces in 10 of 18 rings over 13 seeds. The fallback search makes a staircase's third turn cheap and a one-tile jog
  dear, and prices the turns at both ends onto the ring, so the S-jogs of a2 became one bend or a 2-tile S. A found
  way whose own junctions break the shape rule is searched again without that tile. Under reach 8 a city gets arms.
- Part 2a4 (2026-11-19): fallbacks come from a ring way finder over straights and piece runs, a run spreading into a
  straight at each bend, each stretch at least 3 tiles where the land allows, a grid corner only at a bridge head, a
  ring end or a one-tile gap. It replaces the stub, turn-back, stairs and staircase-to-pieces patches of 2a2 and 2a3.
  Over 13 rings on 10 seeds: grid corners 123 to 18, S bends 57 to 1 (beside a bridge head), lane shifts 1 to 0, all
  rings closed, 0 roads broken off. No V corner between two runs yet: two bends round a straight turn as gently.
- Part 2b, first piece (2026-11-19): a ring way is laid in order, a lone place between two refused stretches joins one
  fallback over both, and growth runs 18 rounds, which clears seed 11's S bend (grid corners 18 to 16, S bends 1 to 0).
- Part 2c (2026-11-19, f19c07521e): every ring gets its boulevard on one code path, the second ring planned as an
  octagon 2 tiles out (avenues.md Built). The staircase-era outer line (`TraceOuterLine`, `FindLineDetour`, `LineRoom`,
  `IsRingJoinSpot`, `LogOuterRingRoom`) is gone. `_ring_band` stays, since every street search meets the ring square on.
- Part 2d (2026-11-20): growth walks stop dying at blocked curves and other towns' roads (avenues.md Built), so every
  city reaches its target. The layouts moved with the draws: 13 of 13 rings close, 0 lane shifts, 4 S bends, each where
  the ring turns onto a bridge (seeds 1, 7, 8, 11), and seed 42's ring has 3 of 4 arms.
- Part 2e (2026-11-20, jgrpp `rings` d61784fea0): those S bends came where a bridge lands a row off the ring's line.
  The way finder priced a short stretch only on a turn at the goal, so a way running straight into the goal place
  after a one-row shift paid nothing for the stretch it cut short there. `GoalShortTiles` prices the ring's stretch
  past the goal as a turn does, and a piece run ending in a grid corner counts as a short stretch, so the fallback grows
  to an octagon bend instead. All 18 rings: 0 S bends, 0 lane shifts. Seed 42's fourth arm aims at the north side,
  a long bridge over water, with no ring tile on land within reach. A failed arm logs its aim at level 2.
- Part 2f (2026-11-20, jgrpp `rings2` ca23f0acd1): that arm and hill seed 21's west arm aimed at a span tile of the
  ring's own bridge, which no road meets from the side. An arm now aims at the ring tile closest to its aim off a bridge
  span or head, and all 18 rings get 4 of 4 arms. 0 S bends, 0 lane shifts. Boulevard fixes are in avenues.md Built.
- Part 2g (2026-11-20, jgrpp `rings3`): ring places and fallbacks skip a tile of another ring's one-way carriageway.
  All 18 rings come out as in part 2f. Seed 21 town 6 reaches its target on every run; the towns left under target
  are island villages, with or without rings (avenues.md Built).
