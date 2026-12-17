# Test console command gotchas

Per-command quirks of the hidden test commands, which the `CC_HELP` strings leave out. Where each command runs (single
player, network, `SYNC_STEPS`) is in [test-commands.md](test-commands.md).

- `peeps_stnames` renames each station not renamed by a player as if founded now, in index order, so an old
  station takes a word before a newer one. A line gives the kind, the rule, the landmark and its tile.
- `peeps_dock` names each new dock again once built and marks DIFFER where the two names disagree, since a dock's own
  water is cleared before founding names it. Its docks stay in the game.
- `peeps_stwords` lists a station's rename ideas in the Ideas order. `apply` and `check` run the command locally, so
  they are single player. `post` sends it over the network, as the company given: the standing save's stations are
  all AIs', so a sync test posts from the server with `rcon` in `SYNC_CLIENT_STEPS`. `gui` opens the rename box with
  its Ideas list open, for ui_shot.sh.
- `peeps_districts` lists each district with the site under its label: satellite, former satellite, the zone kind, or no zone.
  `stops <town>` founds a test bus stop in each district, on each main road out and on the ring, and marks DIFFER
  where the name a stop takes once built is not the one it was founded with. Its stops stay in the game.
- The van trace (`peeps_van trace on`) prints state ticks, while `peeps_later at` takes scaled ticks. Both count every
  tick, so `getfulldate` at load gives the fixed gap between them for that save.
- `peeps_at` holds its lines in memory, so a save drops them. Each line runs at the top of the peep tick it names, before
  any peep wakes, and `script <file>` inside one logs what follows to the run dir, as a month script does. That is
  mid game tick, after vehicles and stations moved, so a `save` there resumes unlike the run that made it.
- `peeps_zones`: a zone line ends with the tiles of its kind, tiles of another house, and the most tiles any of its
  tiles lies from its nearest house of the town outside zones, `>16` past the search cap. `map <town>` prints each
  zone with a ring of tiles round it, three letters a tile: `R` row, `H` hall and `W` works with the side they front
  (`Hsw`), `B` backyard, `A` allotment, `P` pitch, `h` another house, the first letter lower case while building,
  `###` road, `D` a road depot with the side it opens to (`Dne`), `X..` a level crossing, `...` open land, `~~~`
  anything else. A row or hall fronts a road when the cell on its front side is `###`.
- `peeps_zones promenades` ends with a map count whose `big outside` must stay 0. On the standing save every town is
  held from growing, so `demand` alone builds no hotel there, and a test asks for one with `hotel <town>`. A
  promenade line ends with its seafront as `seafront WxH at XxY houses N`, the houses being tiles that held one
  before the zone was laid, or `seafront none` for a promenade behind a street or laid before seafronts existed.
- `peeps_workline`, `peeps_foodline`, `peeps_cargoline`, `peeps_paxline`, `peeps_satline`, `peeps_indairport` and
  `cargodest_testnet` build small modular airports, the runway sized for the plane picked for the leg. They turn the
  noise limit off, level the site and can take down plain houses. A town takes two airports unless
  `difficulty.town_council_tolerance` is 3, so two of them in one run can refuse each other's town.
- A site is checked against what it must serve and accept before it is levelled, and never at sea level, where it
  floods. A line command that fails takes down the airports and planes it built and the company it made, but not the
  land it levelled, and a single player game keeps a company that is its only one. `peeps_satline` and
  `cargodest_testnet` put a town's airport on open land within 14 tiles of the centre, else over its houses.
- `peeps_satline` with no distance puts its far airport by the nearest industry with a crew in the town's satellite
  band, so commuters ride at once and the airport can still seed a satellite, else on open land past the edge. Its
  info line ends `industry N` or `open land`. The standing save holds its towns, so no satellite starts there.
- `peeps_foodline`, `peeps_cargoline` and `peeps_paxline` give the new line's company the top rating.
  `peeps_foodline` needs a grocery food such as DAIR, not MILK.
- A test plane line needs `peeps_supply`, since at day length 28 a producer gives a plane a few units a trip.
  `peeps_cargoline ... join <company>` makes the line's company local, so its acceptance news shows.
- `peeps_cargoline` has no `CC_HELP`. Its last words combine: `unload`, `empty` (unload, leave empty) or `transfer`
  set every stop after the first, and `full` makes the first stop wait for a full load of any cargo. A line it builds
  at load shows its vehicle in a logged `peeps_loading`. Stops after the first must accept the cargo, except one written
  with `+`, so `481+481` puts a farm there. Each plane gets its own orders, so `peeps_line join` adds the second to a
  line, and a plane takes two vehicle ids, its shadow the second, so the planes are 166 and 168.
- A town's founding size is its residents when peeps moved in, so no town sheds until it grows. Tests lower them with
  `peeps_founding`.
- `peeps_hours <industry>` prints anywhere. Its `force` sets a class where it runs and is not saved, so it goes in
  `SYNC_STEPS` and a reloaded save needs it again. A client that joins after a force desyncs, so it never goes in
  `SYNC_START` ([receiving-hours.md](receiving-hours.md)).
- `peeps_tugs escorts <n> [<station> ...]` sets how many escorts a port runs at once. It is game state that is not
  saved, so in a sync test it goes in `SYNC_STEPS`, never in `SYNC_START`, and a reloaded save needs it again.
- `peeps_taker` posts the station window's switch as the station's owner, and a client skips it, so in a sync test it
  goes in `SYNC_START` or `SYNC_STEPS` and switches once. Its `list` prints on both sides, so it suits `SYNC_LOG`.
- `peeps_trainline <company> <LABEL> <industry> <length> [station]` lays a depot, a loading station and a far
  station whose reach holds a tile of the industry, joined to `[station]` when given, and starts a train of 2 wagons
  on plain orders, on no line. It needs a level open strip of `<length>` tiles by the industry and prints why it
  found none. The train needs `peeps_drivers waive` to leave, and `peeps_supply station <id>` to load.
- `peeps_supply station` takes a station's name or its id. `peeps_line order <v> unload <order> transfer` sets a
  transfer. `peeps_line call` ends with `full load at row N,holds` or `holds nothing` for each row where a cargo
  of the vehicle has a full load, one set per cargo type included.
- `peeps_line call <vehicle>` prints each freight cargo's part of the call and the verdict, and `peeps_line cover
  <line> <hours>` ends with `covered N,stayed in N,missed N`. Both only print, so they suit `PLAY_LOG` and
  `SYNC_LOG` ([lines-on-call.md](lines-on-call.md)).
- `peeps_linked <industry>|all` prints each product's linked state, rate, can make, store and held back, and for one
  industry its networks, on both sides, so it suits `SYNC_LOG`. `peeps_linkpass` runs the rate pass where it runs and
  is refused in a network game. `peeps_stock` prints the store as one `stored` figure.
- `peeps_asked <industry> <LABEL> <units>` holds until the next rate pass, once a peep hour, so set it in the same
  script line as the check that reads it.
- `peeps_demand test` founds an industry per C or B row and deletes it after, or borrows one on the map when no site fits
  (fish farms need a sheltered bay, which the standing map lacks) and puts its crew and stocks back. Run C15 and
  B14 to B17 in the fish farm scene,
  `BREAK_STEPS=$'2 script rows.txt\n2 peeps_demand test\n2 script' tools/fishfarm/run.sh <dir> 2`. B13 fails there,
  since that scene keeps the base game's road vehicles.
- `peeps_setstock all shut` closes every intake, store shelves included, and leaves the stocks. A plant's intake
  reopens below half full at the next rate pass, within the peep hour. A store shelf reopens at the next peep midnight
  below half full, or at once there when its day's use is half its room or more. A sync test needs a save that already
  holds the stations.
- Only a depot's purchase list shows refit capacity, hence `peeps_buywin ... depot`.
- Test commands that lay rail (`peeps_motorway try rail`, `peeps_buywin rail depot`, `peeps_railstation`,
  `peeps_line depot <n> rail`) lay electrified rail where the company has it (`TestRailType`), since the train set
  sells no engine for plain rail.
- `peeps_line make` posts `MakeLine` with its GUI callback, which names the group. Order edits reach the line on its
  next tick, so `peeps_line orders` shows the made way back only from the next script on (a month step).
- `peeps_line order <v> del <n>` past the list deletes the whole list, as the order window's Delete all does.
- On a loop both ways (`route <line> both`), `peeps_line order` on a vehicle of way 1 is refused while way 0 has one, so a
  test edits through a vehicle `info` lists as `way 0`. Which vehicles go to way 1 depends on where they are, so a
  later step that needs one runs from the save of a first run.
- `peeps_line passdepot` builds a retired engine (the BR 67) as if still sold, lays plain rail for the turn, and sets
  the replacement for the company's whole fleet, so it runs on a save copy only. `passcheck` finds the layout only in
  the game that laid it. It counts failed renewal news, which age out after `gui.news_message_timeout` days once 30
  news are kept, so a test sets that to 255 first.
- `peeps_wear list` never opens the local company's list, which opens as a group window.
- `peeps_students` needs walk zones, which flood only once the game ticks, so it runs from `PLAY_STEPS` month 2, not
  `PLAY_START`. Its output reaches a month log only inside a `script <file>` block.
- `peeps_watch` logs at `-d misc=0`. `cargodest_info` counters and `peeps_lights presser` and `relighter` reset on load.
- `peeps_motorway` acts as the first company and changes state only where it runs, so it belongs in `SYNC_STEPS`.
  `try house` and `try bighouse` need `place_houses = 1` in the cfg, since that setting
  takes a number there, not its name. The standing save's sets hold no home bigger than a tile, so `bighouse` refuses there.
- `peeps_walkzone <st>` draws a stop's saved zone on the client that typed it and says whether it matches a fresh flood.
  `at <st> <x> <y>` prints a tile's half tiles and how the walk graph reads it, `residents [town]` compares residents in
  zones and in squares. Zones flood when the console line that changed the map ends. `walk <st> <x> <y>` reads the
  same helpers the peeps use and `stale` lists zones a fresh flood would change. Run `stale` at load (`PLAY_START`) on a
  save from an older build to see what a flood rule change does, before the daily pass refloods one station a tick.
- `peeps_stationwin <ids> catchment` presses a station's Coverage button. `peeps_townwin town <id> catchment` presses
  the town window's, which pins the coverage view for the whole map. `peeps_coverage` pins it or holds a stop tool
  with no window open.
- `peeps_shot` in a start script crashed 3 of 20 starts on the stock build (2026-11-10), in the blitter on a draw
  worker thread. For a picture at load, use `scrollto instant <x> <y>` and grab the X screen.
- Un-hiding a vehicle needs `UpdateIsDrawn()`, since JGR caches whether it draws. `peeps_vehshot` needs a video driver
  and writes `<name>.txt` beside the shot: `area <w> <h>`, a `part <front> <n> <item> <dir> <x> <y>` line per drawn
  part, then `end`.
- `peeps_line clone` buys at the depot nearest the source vehicle and fails short of money, so tests on a save without
  infinite money run `peeps_wear money <company> 5000000` first.
- AI companies sell vehicles that wait stopped in a depot, so a `peeps_line` test on an AI's vehicles runs `peeps_line
  human <company>` first, in `SYNC_STEPS` too.
- `peeps_line gui` and `list` print screen centres for xdotool clicks. A `script <file>` log is buffered until closed,
  so a driver closes and reopens it after each command. `gui` also prints the day board (`lineboard`, `linetime`,
  `linelane`) and the diagram, in window pixels. `press`, `drag`, `wheel` and `scroll` act on an open line window at those
  pixels with no mouse, and `stopname` renames a stop. `gui` acts as the line's owner, so another company's line opens
  with its edit buttons on until the game ticks. The standing save opens a "Compatible NewGRF" error at the
  screen centre, which eats the first click there. A command that opens a window takes the keyboard from the console.
- `peeps_airport`: `info`, `tile` and `find` print anywhere. `build`, `remove` and `clear` change state where typed, so
  they go in `SYNC_START` or `SYNC_STEPS`, and the company needs money.
  `classic` builds likewise. `post` sends a build the toolbar's way and works in single player only.
  `fly`, `depot`, `sell`, `startstop` and `close` change state where typed too. `crash`, `break`, `bankrupt`, `when`
  and `after` refuse in a network game. `planes` and `holds` print anywhere, so they suit `SYNC_LOG`. A test that
  counts planes sets `plane_crashes 0`, since a landing at a modular airport can crash as at any other.
  `wind <dir> [ticks]` changes state only where it runs, so it goes in `SYNC_STEPS`. `wind` and `engines` print
  anywhere, and `wind` suits `SYNC_LOG`. `noise` prints anywhere: per town each airport's homes under its strips
  (`noise,town,station,company,homes`), then each owner's points and rating. `planes stand` lists only planes at a
  stand with the `load ticks` left, and `tile` ends a stand's line with `remote` or `bridged`. A diagonal `build` or
  `remove` takes a half-tile track and walks from the first tile's piece, and an end tile off the line is refused.
  `fly` with no engine, like every test plane line, picks the first passenger plane whose range covers the longest
  leg. Their airports need homes within 48 tiles, or the planes wait in the hangar for a crew nobody can reach.
  `<company> small <x> <y> <runway tiles> <ne|se|sw|nw>` builds the test lines' small airport and prints
  `airport,small,ok,station N` or `airport,small,error,<why>`. `holds` also prints `shared`, which must stay 0, and
  `tile` adds `,crossing` on a runway crossing.
- A test that builds orders in code sets `OrderStopLocation::FarEnd`, since `MakeGoToStation` leaves the near end,
  which `CmdInsertOrder` takes only for a train. A road vehicle's order with it is refused as a generic error, and a
  vehicle with no orders stops at every station and loads no routed freight. Check each insert (`GiveOrders` in
  `peep_reach_console.cpp`).
