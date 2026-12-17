# Stranded houses and town shapes for reach
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Why a house a few tiles from a stop can fall outside its walk zone, and the town growth changes that widen reach
without raising the limits. Walk zones are on [walk-zones.md](walk-zones.md), passages on
[walk-passages.md](walk-passages.md).

## The case (user, 2026-11-10)

- Little Prunway, coverage view: a house about 3 tiles from a bus stop is red, with an empty lawn plot beside it (user:
  "that seems kinda ridiculous"). The house faces no street. The lawn is a garden plot inside the block whose only way
  out is a footpath plaza to a far street.
- Cause: the zone flood reaches the lawn the long way, so the house counts as sided and is entered only from the lawn.
  Had the lawn been a house, the red house would be enclosed and crossed into from its in-reach neighbour.
- Where back houses come from on the better roads layout (the user's games, `town_layout = 1`):
  `GrowTownWithExtraHouse` builds a house behind a row once 3 neighbours are houses, and a road bend puts a house on the
  diagonal tile outside the corner. A removed road strands the houses along it whatever growth does.
- Gardens (`IsTownGardenPlot`) are drawn per tile, so most end up as dead-end pockets inside blocks. The passage rule
  refused a footpath from the stop's street into the lawn since the plaza lies within its spacing of 4.

## Decided (user, 2026-11-10: "yes to all three, in that order", then B for back houses)

The rule against walking through houses stays, and reach is not raised. Build order:

1. Back-house rule, in the zone flood and the walk graph alike: a house facing a street or footpath is entered only from
   that side, as now. A house with no street front is entered from its open side or from a reached neighbour,
   whichever is shorter. Read off the map, so the zone's and the graph's enclosed tests agree (today they differ for
   99 of 3,604 buildings). Saved zones flood again on load.
2. Back houses only with a way in (B): growth builds a house behind a row or at a bend's outer corner only where the
   plot touches a street, a footpath, or open land that leads to a street. Otherwise the plot stays empty. Count
   residents lost and stranded houses on a new map. Districts and denser centres make up the residents, as for
   passages.
3. Gardens that line up: the garden draw keys on the plot's line across the block, not its tile, so a garden on one
   street faces one on the next and the two make a walk-through gap. No houses lost, nothing saved. Gardens fill as the
   town densifies and passages take over there.
4. Passage spacing from 4 to 2 (the minimum `GetFootpathShape` needs), since the gain test already counts existing
   footpaths, plus footpaths toward stops (dropped, below): the passage rule also weighs houses a footpath adds to a company stop's
   zone, laid at renewal. Measured together on the standing save: houses taken, refused walks, zone sizes. Footpaths
   toward stops flood per try, so they need a cache or a lighter test.

Not picked: crossing houses at a cost (C), which drops blocks and passages, and raising the bus reach from 6 to 8.
Backyard tiles for the plots B leaves empty are wanted (user, 2026-11-10: "i definitely want those"). Built 2026-11-11
([quarter-tiles.md](quarter-tiles.md)): towns lay a backyard wherever B refuses a house, renewal included.

## Built (2026-11-10, jgrpp branch walk-reach, save v56)

- Step 1: zone residents on the standing save 22,138 to 22,282, flood 0.29 to 0.35 us a tick, the zone and the walk
  graph differ for 0 of 3,152 buildings. Census: 17,786 houses with a street front, 421 back houses with a way in, 159
  with none.
- Step 2 with a follow-up: growth also refuses a plot that takes a back house's last way in. Back houses with no way in
  at creation, new 1024 maps seeds 42 and 7: 557 and 694 with step 2 alone, 0 to 4 with both.
- Engine-placed stores took that land on the first tick (about 210 back houses cut off by month 1). `FindStoreSite` now
  checks the same rule: 0 at month 1, residents down 2.0% and 1.8%, since about 2.5 times as many stores build over
  houses. Not checked: a company's statue and industries placed at map creation (seed 7 has 2 such houses).
- Corner gap closed 2026-11-11: a look in 4 directions missed 25 of 582 back houses on the standing save, so
  `PlotHasWayIn` now steps on quarters as walks do. Back houses with no way in at creation are 7 on seed 42 and 1 on
  seed 7, cut off by a coast object and an industry placed after towns, which run no way-in check. Seed 42 makes
  338,113 residents at creation against 330,904, and its 16-month bench reads 8.7 s against 7.95 s. The check takes
  37 ms over 101,502 calls and a whole-tile fast path changed nothing, so the time follows the bigger world.
- Step 3: the garden draw keys on the plot's x and the y of the nearest street toward the origin, or the reverse, so
  gardens line up within a block. A key on x alone made stripes across the town.
- Step 4, both seeds, before and after steps 3 and 4: footpaths 7.5% and 7.9% of 1x1 houses to 13.7% and 14.1%, work
  walks refused 29.3% and 29.1% to 27.5% and 26.3%, grocery 4.6% and 3.6% to 3.5% and 3.3%. Map creation stays near 4 s.
- Footpaths toward stops dropped (user, 2026-11-11): they laid none on the standing save, even at a threshold of 1,
  since step 1 already reaches the houses behind, and each try flooded whole zones.
- Spacing 2 against 3, new 1024 maps seeds 42 and 7 a month in, after the store fix: footpaths 15.2% and 15.9% of 1x1
  houses against 11.3% and 11.7%, residents 141.2k and 140.4k against 146.3k and 145.8k, town work walks refused 24.5%
  and 22.2% against 26.2% and 24.0%, grocery 5.6% and 4.1% against 6.5% and 4.4%. Kept 2 (user, 2026-11-11).
