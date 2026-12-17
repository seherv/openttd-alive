# Ship tests

The ship test scripts and what each check fails on. Split from [tools.md](tools.md), which holds the other test
scripts and the headless gotchas.

## Ship tests

- `shippace/run.sh <work dir> [months, 24]`: the `ShipPace` AI docks 13 routes on a sea scene map (`sea_map.py`) at day
  length 1 with only the ship set and all water set to 20 m (`peeps_shipdepth`), since the generated shore shallows
  keep ferries off their docks: a 16-tile hop, an inlet to the sea, open water, round an island, the hovercraft, 3
  ferries to a station with 2 docks, and `busy`, 8 ferries started together between two one-dock stations, so they queue
  for berths. `seaside` and `lake` share a station with one dock on the sea and one on a lake apart from it: 8 lake
  ferries queue for theirs, and the lone sea ferry must never wait or brake for an anchorage. `fill` full loads coal at
  a one-dock port that only its feeder `feed` brings, so it must yield the dock. `fill2` and `feed2` do the same with
  passenger ferries at a two-dock port, where no ship yields. Every dock takes passengers, so `fill2` fills only if
  `feed2`'s transfer order puts them off. Each month's script puts a load at each feeder's port (`peeps_waiting`). It
  logs each trip's ticks, its speed the tick before docking, its load leaving each dock and each stay at anchor, and
  ends in `save/shippace.sav`, whose AI only sleeps on load, for clips. `shippace/check.py <work dir> [before dir]`
  prints ticks a tile and the docking speed per route, the berth waits and yields from the engine's `[berth]` lines
  (docs/ports-code.md), and the ferry total as a percent of an older run. It fails on a stuck ship, a failed build, a
  ship with under 2 trips, a berth wait over 3000 ticks, a berth claimed out of turn or away from its route's docks, a
  queue route that never anchored, a `seaside` wait or slow trip, a yield off `fill`, a `fill` that never yields or
  never leaves full after `feed` unloads, and a `fill2` that does not leave full between `feed2`'s first two unloads or
  whose drop does not take passengers. A run takes seconds. A clip or sync run from the save needs `peeps_drivers waive`
  and the `ShipPace` AI in the run dir's or the binary's `ai/`, else a stand-in AI takes the ships. A sync run feeds the
  ports through `SYNC_STEPS` lines such as `1 peeps_waiting ShipPaceFeed COAL 65`. For a stock pace, build a probe with
  `VEHICLE_ADVANCE_FACTOR` and `VEHICLE_SPEED_UP_DIVISOR` at 1.
- `fishcrews/run.sh <work dir> [months, 7]`: the `FishCrews` AI funds a grocery on a town shore and three fishing
  grounds off the north shore of its own sea map (`sea_map.py`), at day length 76, with all water set to 20 m, since
  grounds need 7 m: `none` where only a passenger ferry calls, `one` with a trawler it stops at month 4, and `two` with
  two trawlers. The ships call at each ground's own dock, since a shore dock never reaches a ground's tiles, and a rail
  station tile beside the grocery joins the market dock to it. Each month logs every crew
  (`peeps_crew`). `fishcrews/check.py <work dir>` fails unless nobody is hired at a ground, its dock takes no
  passengers, `none` and the stopped `one` run on contractors, the working grounds reach full turnout, and the catch
  rises with boats, and the end save loads again with the same crews. A run takes about 2 minutes and ends in
  `save/fishcrews.sav`. A sync or screenshot run from it needs the `FishCrews` AI in the binary's or run dir's `ai/`
  and `1 peeps_drivers waive` in `SYNC_STEPS`.
- `sanddredge/run.sh <work dir> [months, 6]`: runs on the same sea map opened to its north edge (`--open`), so the
  industry regions count it as sea and a sand bank there would meet their rules if they stopped skipping water types.
  All water is 20 m, since banks need 7 m. The `SandDredge` AI funds a glass works in the town pocket, a dock below it
  joined by a rail station tile beside the works, and two sand banks off the south shore.
  `none` has no dredger. `one` has a Zeeland Hopper Dredger loading at the bank's own dock. The run ends in
  `save/sanddredge.sav`. `sanddredge/check.py <work dir>` (tools/ on `PYTHONPATH`) fails unless nobody is hired at a
  bank, both hold one dredger's 4 jobs, `one` reaches full turnout, `none` runs on contractors, both banks build their
  dock, the glass works makes glass, and the end save loads with the same crews. Nothing in the scene buys
  glass, so the works fills its store once and each bank's output then falls month by month, as linked production
  holds them back (docs/design/linked-production.md).
- `platform/run.sh <work dir> [months, 7]`: runs on the same open sea map with all water set to 20 m, or no ship
  leaves the depot in the shore's shallows. The `Platform` AI funds two offshore
  platforms, `near` 41 tiles off the town's shore and `far` in the sea's far corner, then a crew dock, a ship depot and
  a supply dock on the town's shore. A Cape Spear Trawler carries bread from the supply dock to `near`'s own dock, and
  run.sh puts bread waiting there in months 1 to 4. The AI logs each month's food stock and its peak. The run ends in
  `save/platform.sav` and loads it again. `platform/check.py <work dir>` (tools/ on `PYTHONPATH`) fails unless both
  hold 24 jobs, `far` stays at the contractor floor, `near` runs on crew boats with its crew changing while bread
  comes and on contractors once it runs out, its food rises and falls, and the reload keeps the crews. Until crew
  boats and stays exist, `near` fails by design. A tanker takes `near`'s oil to a refinery on the shore. A refinery
  needs water beside its ring and every flat tile on this map lies past a ramp of slopes, so the AI digs 3 tiles of
  river beside the site first (`enable_build_river`), builds the oil dock on the shore and joins it to the refinery
  by a rail station tile. It logs `fail oil dock takes no oil` when the dock does not reach the refinery.
- `fishfarm/run.sh <work dir> [months, 4]`: runs on its own two-bay map (`bay_map.py`). The `FishFarm` AI funds a fish
  farm in each bay, `reached` in the west and `cut` in the east, whose shore base it cuts off from the pens. It builds a
  supply dock and a ship depot on the south shore, and a market dock with a grocery at the head of the west bay, the
  buyer the farm needs to make fish, joined by a rail station tile beside the grocery. All water is 10 m, inside the
  farms' 7 to 12 m, or the fish ship's 5.5 m draft never leaves its depot in the shore's shallows. A ship feeds
  `reached` grain, or slop with `FEED=SLOP`, and a fish ship takes its fish to the market. The run ends in
  `save/fishfarm.sav` and loads it again.
  `fishfarm/check.py <work dir>` (tools/ on `PYTHONPATH`) fails unless `reached` runs at full turnout on its workboat,
  every drop is at the pens, fish is made and taken each month and feed brought, `cut` runs on contractors at a quarter,
  the crew out and back add up, and the reload keeps the crews. The fish ship comes in by a buoy past the workboat's
  landing. In every run no company ship stops on that landing, no crew waits at the pens for a standby vessel, and a
  workboat searches for the pens at most once a morning. `BREAK=1|2|3|4` breaks `reached` from April (cut its shore
  base, stop the fish ship on the berth, demolish the town, wall its landing in with ship depots at night), checked with
  `--broken`.
- `quays/run.sh <work dir> [months, 5+]`: month 1 builds, as the `QuayPace` AI's company, a 6-tile sea quay (station
  Q), a pier, a far quay with a classic dock beside it, a canal quay joined to Q on a canal apart from the sea, and
  two river quays, on its own sea map (`quay_map.py`) at day length 1 (`peeps_quay`, `peeps_airport ... water`),
  with all water set to 20 m as in `shippace`. A
  ferry, a big tanker, a big bulk carrier and a small tanker (1, 3, 3 and 2 tiles) full-load at Q, so the bulk carrier
  waits while the small tanker takes the last 2 tiles. Three 2-tile ships full-load at the pier, one each side. Barges
  shuttle on the canal and the river. Month 3 removes the pier's tip under its ships and month 4 builds it back.
  The south shore holds a station per case: a 3-tile ship calling at a 2-tile quay, a 1-tile quay whose only water a
  rival dock takes, where a tanker full-loads, a quay where a tanker full-loads while a rival dock goes up beside it
  in month 3, a busy quay where 6 tankers full-load in turn, with a rival pier built in month 3 beside one at
  anchor, and a basin station whose sea quay a rival dock takes and whose other quay lies on a canal basin, where a
  tanker full-loads. Two piers rooted on slopes, their water NE and NW, are each refused once and then built
  (`piers.txt`). Terminal stations 11 to 13 stand on the north shore, all fed by `peeps_waiting`.
  Two tankers are at T, one before its tank farm. A bulk carrier at B is before silos and cranes, and month 3 removes
  its silos mid-load. A ferry is at a pier with a passenger terminal at its root. Month 4 removes the far quay's tile
  under its cranes and builds it back, then tries 5 pieces the game must refuse (`terms.txt`), the last across T and a
  1-tile quay built beside it as a new station. Month 3 builds station M after the anchor case, since an earlier build
  moves its anchor spots. M is a 6-tile quay with a tank farm behind its middle 2 tiles. The AI names it `Middle` for
  `peeps_waiting`. A tanker on a full-load order gets 60 units of oil there, so it holds its stretch, and a bulk ship
  then moors beside it and waits for coal that never comes. The farm sits where the tanker's approach column makes the
  middle place win the distance sort, so a build that offers it fails the case.
  `quays/check.py <work dir>` reads the engine's `[berth]` lines and fails on a crash, an assert, no end save, a
  failed build, a cache check line, a ship that never moored, two stretches over one tile, a ship moored off its
  stretch's middle or lane or across it, a claim on the wrong water, a wait over 40 days, no long ship waiting while a
  short one takes the gap, no yield, or never a ship on each side of the pier. On the south shore it fails on a long
  ship that never takes the short quay, a nomoor or basin tanker that takes a stretch or does not stay loading on a
  docking tile, a rival tanker that does not end on its whole stretch, a ship at anchor on a
  docking tile, no ship at anchor where the pier goes up (`anchor.txt`) or one there that never weighs anchor, or the
  slope piers not refused and built in turn. It fails on terminals when the tanker before the tank farm does not
  load in 1.6 to 2.5 times less time than the other, the bulk carrier does not slow from full to half speed when its
  silos go, the ferry loads at half speed, a `terms.txt` piece is built or refused for another reason, or a ship
  holding a classic dock's berth loads by terminal speed. At M it fails when the tanker does not moor along the
  farm or loads below full speed, or when the bulk ship finds no room, as when the tanker splits the quay in the middle.
  The end save is `save/quays.sav`. A run
  takes seconds. A sync run from the save needs `QuayPace` in the binary's `ai/` and `1 peeps_drivers waive` in
  `SYNC_STEPS`, never in `SYNC_START`, which runs on the server alone.
- `tugs/run.sh <work dir> [months, 3]`: pilot boats and tugs on the quay map. Month 1 builds, as the `TugPace` AI's
  company, quays E and T with cranes, four south quays, one per break case, two canal quays and two quays P on a basin
  in the town's pocket. A second company, the idle `TugIdle` AI, is there because the game never deletes its last
  company. E calls a big and a small ship. T's two big ships take turns, the first full-loading, so the second moors
  beside a moored big ship. The canal ship comes in alone once the AI removes its depot. Once the canals are dug, all
  water is 20 m, or the big canal ship never leaves the 4 m canal's depot. When a break route's big ship
  lies held, the AI removes its depot, skips its order, puts a buoy on its berth or demolishes its quay. Every port but
  P runs one escort at once (`peeps_tugs escorts 1`). The last month saves, then deletes the AI's company as a
  bankruptcy would, and the run loads the save again. A third run plays `save/tugs_m2.sav` to peep day 2, when the
  town's hired pilots and tug crews first come in, into `staffed.log`. That save also serves screenshots.
- `tugs/check.py <work dir>` fails on a fault: no escort at E or one for the small ship, two escorts at once at a
  station, a T ship never brought in or never moored beside the other, a canal escort, a break that leaves an escort or
  boats out, boats left after the company goes, a reload with no lone big ship, or a P ship never piloted in by town
  staff. In both runs it also fails on the hull of a ship of 2 tiles or more over a quay, pier, shore or moored ship
  while the ship is towed, glides to moor or leaves (`[escort] hull over` at `misc=3`), on a boat beside its ship or on
  its way home inside a moored hull (`in hull`), and on a ship stopped for its boats before it braked to a crawl.
