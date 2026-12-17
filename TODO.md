Priorities (user, 2026-10-29): 1 finish industry and vehicle items, 2 the remaining peeps work, 3 the day and night
cycle, 4 routes and timetables, 5 world generation (ring roads, main roads, room for big stations, and the world itself:
mountains, rivers). Items below stand in that order.

discuss: our own vehicle set. Every mode built, play build 2026-10-28, motorway speeds and the city bus off sale 2026-10-29. Next: tune by playing. Checkpoint in docs/design/vehicle-set-roster-and-scouting.md.
discuss: faster vehicles merged. Defaults for review: paces 60% road 78% train 52% ship,
  crossings bar a tile ahead. Planes stay stock, ship dock braking liked (user, 2026-11-19).
  docs/design/longer-peep-day.md Faster vehicles built.
build: diagonal roads (B, user 2026-11-17), owned by the Diagonal roads session with the straight town roads directions.
  Steps 1 to 6 and the rings (docs/design/diagonal-rings.md) merged by 2026-11-22, the drawing rewrite
  (docs/design/diagonal-drawing-rewrite.md) on 2026-11-26. Look fixes
  for junction asphalt and square taper joins merged 2026-11-26, and the one-sided pair cap's U-turn bulb the user
  picked, 17 cap kinds a pair end. Step 7 motorway engine, refusals, look, slopes, joints and foundations merged
  2026-11-26 (docs/roads-diagonal-motorway.md), both median layouts stay (user), flat piece tiles, shared rail posts
  and one median rail through a pair's bends and past a partner's open end on 2026-11-27. The paired look finish
  merged 2026-11-29 (docs/roads-diagonal-motorway-look.md), all in play from the 2026-11-29 freeze. The edge
  cases (a lone piece's look K12 and K13, cap rail rows at 1x, the straight's dead end K14 and K15) merged
  2026-11-30, in play from the 2026-12-01 freeze. The brighter night joint is dropped (user).
  docs/design/diagonal-roads.md.
build: close a motorway joint tile's open end (user, 2026-12-01). A one-tile straight between a diagonal piece
  and nothing keeps its open look, since the piece's cut draws that tile and paints no cap. The cut must paint the
  dead end there (docs/sets-motorway.md, K14). About the size of the lone piece work (K12). Crop in
  shots/edge_parked_open_joint.png, delete it when built.
later: road improvements, debatable (user, 2026-11-17): mini roundabouts, junction turns for player vehicles and at
  lit junctions, more from traffic lights. docs/design/roads-improvements.md.
discuss: car-free old centre with car parks at its edge. Agreed in kind. Open (user): its look, terraces and trees at the
  kerb, after a mockup sheet (docs/design/car-parks.md). Car parks and kerb cars are being built on branch car-parks.
discuss: plane stats. Every decision is built. Open (user): more play with plane stats later, and a lower
  acceleration before modular airports (docs/design/custom-airports.md Plane movement). Checkpoint in
  docs/design/vehicle-set-train-ship-aircraft-builds.md.
discuss: road stops that hold more vehicles. Lay-bys and yards built, art and truck sheds in game. Open: a semi fits 1 tile. Checkpoint in docs/design/roads-u-turns-bus-bays-and-laybys.md.
discuss: step A. Stages 1 to 5 and the industry workers slices are built, their defaults to tune by playing. Checkpoint in docs/design/step-a-status.md.
discuss: town needs. Goods and clinic trips, medicine keeping 60 days and a cheap store search built 2026-10-23. Open: a worker's clinic visit skips its shift unpunished. Checkpoint in docs/design/needs-loop-goods-and-clinic-trips.md.
discuss: numbers that read wrong. Watch farm growth in play first, then collect other figures the user finds wrong. Checkpoint in docs/design/town-needs-stores-demand-model.md.
discuss: industry orders. Built on my defaults, marked (default) in docs/design/linked-production.md, freight-departures-on-call.md and receiving-hours.md. Opening need (B, stock lengths by cargo) and where a need goes built 2026-12-10.
trim rules and wiki (agreed 2026-12-10): rule files, then a current-rules page for industries, town needs and life, council, vehicles and drivers, world generation. Other systems get theirs when next touched.
build: festivals until about 05:00 at peak, New Year's Eve, and lines that plan for both ahead (agreed 2026-12-17). Blueprint first. Page: docs/design/festival-nights.md.
discuss: quiet times for changes without stranding. Judge by playing whether a quiet night is enough. Checkpoint in docs/design/quiet-times.md.
discuss: stops that reach a town only by rides the plan rejects. Three options, the first built as my pick. Checkpoint in docs/design/company-ratings-liked-company-order.md.
discuss: how much news, and where a followed town's details go. UI, so a design pass with 2 or 3 directions and previews comes first. Checkpoint in docs/ui/news.md.
later: PeepsAI ships. Planes and their tests waited for the modular airports build (user, 2026-11-16), finished
  2026-11-17. They still need a script API for airport pieces. docs/design/testing-ais.md.
later: PeepsAI catches up with the game (user, 2026-11-19). Its freight trucks run nearly empty and its rail links lose
  money, so nearly all the standing save's income is passengers. docs/design/testing-ais.md Catching up with the game.
  Only 4 of the save's 1,229 products, farms selling to towns, have a stop the demand survey counts, so regress runs
  no plant chain. Only the `peeps_demand test` C and B rows cover plants (2026-12-10). `IsGroceryType` compares English
  shop names, so in a Spanish game no shop counts as a grocery (2026-12-15).
later: three checks of the industry set test fail on `peeps` too (2026-12-16). The canal basin's refusal reads
  ERR_UNKNOWN, and the AI finds no site for its bugo farm (ERR_UNKNOWN at every try), so it logs no month and neither the
  bugo nor the sea station check has data. industryset/test/.
later: timed connections between lines (a line waits for another's arrival, peeps plan the change). After the prototype, see docs/design/timetables-and-routes.md.
later: world generation on 4096 maps. Island groups line up along a thin sea strip and only 14 of 32 fit. Pick: scale sea depth with map size. docs/design/world-generation-for-reach.md.
build: world generation, after the prototype. Steps 1 to 5 and quarter zones built in peeps (land, towns, visible
  rings, angled roads, green strips, zones). Next: a main road look of its own and homes over ticks. Checkpoint in
  docs/design/world-generation-for-reach.md, streets in docs/design/roads-town-streets.md.
later: own house set for homes, only if ITL's numbers get in the way. Quarter tiles are built
  (docs/design/quarter-tiles.md), cemetery, park square, old centre and dock quarter wait for art (quarter-zones.md).
End of project: draft a bug report for NML on multi-tile house badges, as a thank-you. NML
  0.9.0 asserts on them, and the fix on NML master (#429) passes one badge list per tile to a function that takes one
  list. Our sets no longer hit it, since the stores became industries. The user reads the draft before anything is
  filed.
discuss: where people want to go (liked 2026-11-19). The missed rides layer is built as its first half and takes the
  employment and tourism rows. Shape it once the layer is in play. docs/ui/missed-rides.md Later.
test: the `artic` row of `tools/uturn/` fails since empty lorries wait in their depot without freight (2026-12-15).
  Give the row freight to haul, so articulated turns at a stop are tested again.
fix: tools/shipdepth/run.sh fails two checks on peeps since before 487568fee7: bank_deep never reaches the east dock, and lost_deep is not lost.
split: docs/refactor/2026-12-02.md (33 KB, over the 25 KB cap), split by region once the refactor log stops growing.
split: docs/tools.md (25.2 KB, over the 25 KB cap), split by concept once no other session is busy here.
split: docs/peeps-industry.md (25.0 KB, over the 25 KB cap), split by concept once no other session is busy here.
discuss: launcher icon, a bugo in the stationmaster's cap in place of the bus (user, 2026-12-17). Next a sheet with a
  cricket, an isopod, a ladybird and a mantis. The picked one gets its 16 and 20 pixel sizes by hand, as the bus did.
Launcher releases, page docs/design/launcher-releases.md. Release 1 is a draft on GitHub, which nobody else sees.
  `tools/windows_build.sh` and its repo go once a release worked.
  The first public release waits until the game is fully tested and the repo has its README (user, 2026-12-17).
