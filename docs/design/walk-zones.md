# Walk zones: a stop's walking reach

Town streets, lanes and the roads checkpoint are on [roads-town-streets.md](roads-town-streets.md).

- Walk zones (user, 2026-10-22: "i totally want walk zones", a stop's reach as "a radius of n tiles walked through
  feasible paths"). A stop's walking reach floods out a set number of walked tiles, so it is irregular: railways,
  motorways and water stop it, and level crossings, road bridges and crosswalks let it through. It replaces the
  catchment square for peeps boarding and getting off, shows on the map as the stop's coverage, and gives drawn walkers
  and light presses their way. Walks to work and the shops, which end at no stop, keep to their side of the cuts. The
  walk graph (user, 2026-10-22): open land crossed anywhere, streets walked along and crossed only at crosswalks and
  zebras, houses only a walk's ends, roads with grass verges crossed anywhere (TODO.md roads line). The reach (user,
  2026-10-22, "fine for now"): 6 walked tiles for bus and tram stops and 10 for train stations and airports, with a demo
  of the zone on the map wanted first. Unless the user objects, only peeps use zones, freight and mail keep the
  catchment square, and the coverage overlay and build preview show the zone.
  - Slice 1 built 2026-10-23 (jgrpp 28fc414, save v38): zones are saved game state, each flooded again the tick after
    a tile in its box changes how walkers can cross it, which the map setters mark, with a daily flood of every zone as
    a safety net and `peeps_check` failing on a stale zone. Picked over flooding every zone each 256 ticks (+17 us a
    tick, 65% of peep cost) and over unsaved zones, which one missed setter would desync. Zones start only from
    passenger parts, each at its own reach, docks at 6, so a lorry-only station has none. Every peep read of a
    catchment uses the zone, and so do passenger acceptance and the Supplies line.
  - Measured on the standing save, 3 months side by side: zones cost 0.7 to 1.0 us a tick, and peep cost rose about
    0.9 us more from 38% more peeps boarding. Zones reach 22,093 residents against the squares' 17,520, of 269,236,
    while 1,786 residents a square reached are in no zone. In the test scene, clearing a bridge cut the zone the next
    tick.
  - Coverage overlay (user, 2026-10-23, "everything reachable should be blue"): only the walk zone, in the usual
    coverage blue, the station light blue, and a lorry-only station's square in blue as now. Freight-only tiles are not
    drawn, so a railway's or motorway's cut stays visible, and freight reach shows in the station window's acceptance
    text. The town overlay paints a house blue in a zone, else red. The build preview matches. Slice 1 drew the
    freight-only tiles white, as the user first picked, and slice 2 drops them.
  - Slice 2 step 1 built 2026-10-23 (jgrpp 90dd11c and 7074c8a, scene in `tools/walkzone_show/`): the overlays above, and a
    build preview that draws the zone a bus or tram stop, rail station, dock or airport would get in place of the
    square, flooded from the selection at the part's reach; truck stops keep the square. The build window counts
    passengers by that zone. A preview flood at reach 10 takes 50 to 80 us (a 1x4 platform 50, a 6x6 airport 68,
    median of 101), and runs only when the selection, the kind or a tile in its box changes, so it is not noticeable.
    A part placed beside one of the company's stations shows its own zone beside that station's whole zone, which the
    adjacent-join highlight already draws, and a distant join shows the new part's alone.
  - Slice 2 step 2 built 2026-10-23 (jgrpp walk2, scene check `tools/walkzone_show/walks.py`, save still v38): each
    part's reach floods apart from 0, so a mixed stop's bus part reads its own distances, with the same zone tiles.
    A walk to the stop a peep boards at, or from the stop it got off at to its target, takes the zone's walked half
    tiles, 11 ticks each, to the place's nearest tile, and keeps the straight walk where the zone misses the other end.
    Its light presses follow one shortest way traced over the walk graph, pressing a lit tile only where the way
    steps across one of its arms, never one it walks beside. A peep at a stop walks on, and earns the rescue reward,
    only where the zone reaches its target, so a shopper there walks 6 or 10 walked tiles, not 16 straight. A target
    on a station's sign tile, a guest's bed or a tour's destination, keeps the straight walk, since no other stop's
    zone holds a station tile. Walks with no stop keep the straight walk and the L of presses until slice 3.
  - Measured on the standing save, 3 months side by side with the 8 biggest towns lit: 15 of the 134 zones changed,
    all mixed stops, by up to 8 half tiles, none in its tiles, and every one-reach zone came out the same. Zone floods
    went from 0.5 to 0.9 us a tick to 0.6 to 1.0, and peep cost from 25.1 to 25.6 us to 26.0 to 26.2 (a busier
    first run read 39 to 43 both, floods 0.6 to 1.0 against 0.7 to 1.4). Single-reach preview floods got faster, 45 to
    39 us at reach 10. Boarded 48,517 against
    48,740, let off elsewhere 76 against 65, strandings 308 against 291, rescues 0 both, and the zone let 18 more
    peeps walk on and stopped none. 97% of walks to and from stops ran by the zone, at 42 to 47 ticks against 79 to
    85 for the straight walk from the sign, since the zone measures from the nearest part to the nearest tile in half
    tiles, and an adjacent house is half a tile off. Presses 580,909 against 585,620, and press cost 3.40 us a tick
    against 3.37: a zone walk takes 0.36 us, and only the 9% whose zone holds a lit tile trace a way.
  - What the trace misses: of equally short ways it presses only the first in its fixed step order. A mixed stop's
    time counts only parts that reach the place within their own reach, while the trace runs to the nearest part of
    any reach. A zone gone stale against the map can leave no way, and then the walk presses nothing.
  - Slice 3, walks with no stop (measured 2026-10-24, jgrpp branch side-measure 075e2c0, 2 months on the standing save):
    a label per tile for its side fails, since a railway open at its ends joins both sides round them, so what is left
    is a walk bounded by the walk limit. Of 86 straight walk decisions a tick (32 the commute pass rechecking the same
    pairs, 30 every workplace candidate of an outing), a tile walk cut only by railways, motorways and water (R1)
    refuses 0.7%, at 46 us a tick, 11 us when a cut distance field skips the 83.5% with no cut near (the field builds in
    9 ms, 25 us per changed cut tile, 0.07 us a tick). The stop zones' own rule (R2) refuses 33%, 23% walking between
    every tile of both places, nearly all from walking round blocks of houses, rarely from streets with no crosswalk, at
    67 to 102 us a tick, against 21.8 us of peep cost.
  - Picked 2026-10-25 (user: "conceptually we didn't want to cross blocks of houses"): R2, the stop zones' walk graph,
    for every walk, at 10 walked tiles to work and 20 to the shops, raised from 8 and 16 since walking round blocks
    makes walks longer. Each place counts from its nearest tile. A house with no walkable tile beside it crosses its
    neighbours to one, as the walk graph says. Answers are cached by pair of places and dropped when a tile in the
    pair's search area changes, through the setter marks. To validate before the build: the cache's cost, hit rate and
    drops a tick, and whether the walks it stops turn into rides, other jobs or lost trips.
  - Validated 2026-10-25 (jgrpp side-measure 12c9c49, B switched on against c78ecb6 on the standing save, 2 months, and
    6 with every store fed each month): 8.2 million cached answers matched a fresh search. The cache hits 99.1 to 99.6%
    of 128 lookups a tick, and needs per-block signatures of what the walk graph reads, since raw setter marks drop it
    to 59%. Peep cost went from 23 to 42 us a tick, of which the searches are 1.5 to 3.3 and most of the rest lookup
    overhead: outings check every workplace candidate (42 a tick), walk times look up again (29), the commute pass
    rechecks its pairs (33), and the prototype times each lookup. Settled at month 6: employed +2.9%, riding commuters
    844 to 1,103, boardings -15%, from 1,700 fewer outing rides, since an outing to a station's area within 10 walked
    tiles of its nearest tile now walks (496 to 2,194). Refusals are mostly the detour to a junction's crosswalks to
    cross a straight paved street, which only a player's zebra crosses mid-block, so the job search loses half its
    walking candidates. Switching mid-save broke walking jobs, whose peeps skipped days until they quit after 5, with
    work mood at 13% for 3 months, as a railway laid through a town would. 88 houses (1,868 residents) cross a neighbour
    to a street, and 46 industries (352 jobs) have no way in within 20. The build must: look for another job or ride
    when a walk breaks, mark `ToggleSnowOrDesert`'s crosswalk change since the cache has no daily backstop, make
    buildings nodes of the search so it matches the zones, bring FindWalkingWorkplace, HasGroceryInWalk and the link
    graph demand's straight tests in line, and cut lookups to keep B within 5 us a tick.
  - User, 2026-10-25, on the lookups: "people don't change jobs often, or vary their commute routes too much ... we
    could even make decisions days before they actually happen". Proposed: a peep decides walk or ride to work when it
    takes the job or moves, keeps the answer and the walk's length, and checks it again once a peep day at its own
    planning time, so a railway laid through town changes it from the next day. Trips, walk times and the commute pass
    read the kept answer, an outing checks only the place it picks, and only one-off trips (going home from a visit or a
    store) look up as they go. The kept answer is saved, a save change. A station counts from its nearest tile, so an
    outing near a station's area walks (user: "station's area is better").
  - Automatic zebras (user, 2026-10-25, "a good idea"): towns would paint zebras so walkers cross straight paved streets
    mid-block. Previewed the same day (jgrpp side-measure bc58c9a, `peeps_zebraplan`, Honningstone shots in the session
    scratchpad), and they barely help: with every paved road crossable anywhere, only 424 of 18,714 refused work walks
    (2.3%) and 34 of 1,010 homes with no grocery in reach get through. One zebra mid-way on every straight stretch of 3
    or more tiles (870 zebras) lets 0.8% through and in a month made 125,488 walk turns, vehicles refused at 2,135 of
    3,197 asks. Placing them where refused walks cross puts only 14. So B's refusals come from walking round blocks of
    houses, not from crossing streets, which corrects the validation's reading of the lost-walk maps. Of the refused
    work walks, 7,696 are up to 2 tiles over the limit, 5,927 3 to 5, 3,821 up to double and 1,270 further.
    User, 2026-10-25: automatic zebras dropped. Passages through long blocks wanted ("you don't just walk over your
    neighbor's house to get anywhere"), after a discussion, with new art and town generation changes allowed. Fewer
    boardings are fine, since the new town generation should spread towns out. Limits stay 10 and 20. Footpath plots
    picked, on [walk-passages.md](walk-passages.md). Agreed 2026-10-25: the build takes the pair cache and kept
    decisions together, passages after it.
  - Built 2026-10-26 (f4ef08f, 2388c56) and on peeps. Standing save, month 4: peep cost 31 us a
    tick against 23.8 base and 51.9 with the cache alone, 36 lookups a tick against 171, 0.5 searches. Employed 69,591
    against 66,696, boardings 13,109 against 16,510. The 16-month bench on a new map takes 4.7 s against 4.0 base, 32.8
    us a tick against 14.9, over the 5 us target, from searches into a cold or stale cache while towns grow. The first
    month after a load peaks at 3.2 ms once, the grocery searches of the town homes step. The graph's enclosed test and
    the zone's differ for 99 of 3,604 zone buildings.
    User, 2026-10-26: merge it over the target, build passages, then cut the cost on the graph they change ("do
    passages first then we'll cut").
  - Cut merged 2026-10-28 (jgrpp 5bdb4ec406, 95af65fb7a, game state bit-identical: `peeps_walkpairs verify` 0
    mismatches in 8.7 million hits, same_test over 16 months, regress passed). On the bench 82k of 88k searches are
    first-time pairs as towns grow and 5.6k stale, so finer blocks gain nothing. A search is about 29 pops at 3 us, and a
    flood from a home about 1,000 pops against about 7 pairs searched per home, so both earlier ideas lost. Half of
    `FindWalkingWorkplace` went to btree lookups in the block sets, now row arrays (docs/walk-zones-lights.md). Peep cost
    a tick in turns, base (pre slice 3) / before / after: bench 18.1 / 34.2 / 27.5 us, wall 4.37 / 4.99 / 4.83 s,
    standing save month 4 22.1 / 33.2 / 26.9 us. The standing save meets the target of 5 us over base, and the bench's
    growing towns stay 9.4 us over base, 4.4 over the target. Of the walk cost, cold searches take 7 us a tick, 31
    lookups 5 us and the passages' start pass 1.3 us.
  - Accepted 2026-10-28 (user: "more or less convinced to let you accept the 4.4"). Then (user: "sounds like something a
    normal human would plan beforehand") a visit looks up its walk home only near home time, since with the longest
    walk (20 halves, 40 shopping) and margin still in the time left the visit is never cut. The leave lookup stays.
    Merged 2026-10-28 (jgrpp 982697f3b8, no save change, random draws shift, regress 4 months passed). Bench, 6 rounds
    in turns: visit lookups 4.98 to 1.17 a tick, all lookups 31.1 to 27.2, peep cost 29.0 to 27.7 us, wall 5.10 to
    4.92 s.

## How far peeps walk

Settled 2026-11-10: reach stays at 6 and 10 walked tiles, and towns widen it by their shape instead, on
[stranded-houses-and-town-reach.md](stranded-houses-and-town-reach.md).
