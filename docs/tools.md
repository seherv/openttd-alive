# Test scripts and scouting tools

The scripts in `tools/`, beyond what AGENTS.md Testing says. Set tests: docs/sets.md.

## Standing tests

- `standing.sav`, built by `testbase/make_standing.sh <work dir> [out save]` in under 2 minutes
  ([testing-ais.md](design/testing-ais.md)): a 1024 map from seed 3 in 2020 at day length 76, with all our sets and
  infinite money. Company 1 is human, for `SYNC_JOIN`, and companies 2 to 4 run PeepsAI's city (24 towns), link and
  freight roles. The script fails unless all 3 plans finished, and runs `peeps_founding all 99` before the save, so towns
  sit past their founding size and need power. Rebuild it after a change that repopulates peeps on load.
- PeepsAI trucks eggs, clothes from wool, coal, and medicine from oil wells through a refinery and a pharma lab to a
  clinic. The clinic is full when the save starts, so both medicine trucks hold, loaded, at the lab's stop until it has
  room.
- A save whose AI is missing gets a random one, the stock AIs in `~/.local/share/openttd/content_download/ai` included,
  and a newer version of it starts without its save data, so `play_test.sh` and `sync_test.sh` stop on either and
  `test_logs.py check` fails it. Rebuild the save after a PeepsAI version bump.
- `sync_test.sh <dir> [months] [day length] [save]`:
  - The server runs in real time until the joined client has caught up, then at 20x (`peeps_speed 2000` in its
    `on_server_connect.scr`), about 3 s a month. Every line is compared from the second month.
  - `SYNC_START` runs on the server before the join. `SYNC_STEPS` lines read `<month> <console line>`. Only state-changing console lines that run on both sides belong in `SYNC_STEPS`. Code that runs only while drawing needs `SYNC_CLIENT_DISPLAY`.
  - Each month script runs `peeps_info reset` after logging, so both sides' counters cover the same ticks. A client that joins after the first month fails the test.
  - Logging `peeps_lights` needs `1 peeps_lights reset` in `SYNC_STEPS`.
  - `SYNC_AIS="<AI folder>..."` copies a scene's own AI to every side, so a scene's save runs. The platform scene's
    `save/platform.sav` needs `SYNC_AIS=tools/platform/Platform`.
  - `SYNC_JOIN=<company>` (from 1) joins the client to that company, so it gets the news a dedicated server never runs.
  - The server refuses a client joining an AI's company ("wrong company in DoCommand"), so on the standing save only
    `SYNC_JOIN=1` works.
  - `SYNC_CLIENT_DISPLAY=<X display>` runs the client under SDL there (`SYNC_CLIENT_SIZE`, default 1920x1200, start the
    X server first) and grabs its screen every `SYNC_CLIENT_SHOT` seconds (default 30) into `client/shots/`. Such a
    run stays in real time.
    `SYNC_CLIENT_STEPS` lines run on the client alone, for `scrollto` and `zoomto`.
  - Puerto de la Merced (town 0), the biggest town, runs the city role's first tram and bus. `peeps_lights town 0
    zebras` in `SYNC_START` lights it.
  - The server loads the save as it is, older copies of the sets included, so a slip in a load upgrade shows as a desync.
- `play_test.sh <dir> [months] [day length] [save]` takes `PLAY_START`, `PLAY_STEPS` and `PLAY_LOG` alike. It then
  loads its end save for 10 ticks (`reload.txt`, `reload.log`), since the sync test's client joins at month 0 and only
  a save written mid-game holds what a load check can outgrow.
- `same_test.sh <dir> <binary A> <binary B> [months] [day length] [save]` proves a refactor changed nothing against a
  build kept with `freeze.sh`. A binary copied alone loads the live build's newer language file and refuses to start.
  The month logs include `peeps_digest`, so compare only builds that both have it.
- Each test freezes the live build first (`PEEPS_BINARY` passes one in). Scripts refuse a run dir they didn't make (`.peeps_test_dir`). Each copies the built sets into `newgrf/` with no check they are current, so build them first.
- Test console commands are always built, hidden unless the game starts with `PEEPS_TEST=1`, and work in a network game when both sides set it. `ui_shot.sh` shoots the GUI on Xvfb `:77` (`SHOT_DISPLAY`).
- `copy_grfs` copies our 7 built sets into `newgrf/` and PeepsAI with its libraries into `ai/`. ITL Houses loads from
  `content_download/newgrf`. A missing set, or one whose `min_compatible_version` is above the save's, pauses the game
  and stops the test. A set copy in `~/.local/share/openttd/newgrf` beats the run dir's when its md5 matches the save.
- `tools/mockups/game_window.py` draws mock windows in the game's brown or grey look over a real map shot, for a
  layout sheet before any C++. `problems_window.py` beside it is the example, `line_window.py` and
  `line_day.py` the ones with icons.
- `ui_shot.sh <work dir> <save> <out prefix> <seconds>...` runs `UI_SHOT_START` only at load. Set `UI_SHOT_CROP=WxH+X+Y`
  to keep only the window under check (`import -crop`), since a whole 1920x1200 shot costs far more tokens to read. Type a later line with xdotool on `:77`: `key grave`, `type <line>`, `key Return`, `key grave`.
- A map shot zoomed in: a start script's `zoomto` and `scrollto` move the loaded view, and `screenshot big <name>` writes
  `<work dir>/screenshot/<name>.png`. Xvfb has no window manager, so keys go to the window under the pointer: a game
  window smaller than the screen needs `xdotool windowfocus $(xdotool search --pid <pid> | tail -1)` first.
- `diagonal_shot.sh` and `bend_shots.sh` stop on a taken `SHOT_DISPLAY`, since a game on another session's server takes
  the keys (letters act as hotkeys, `p` pauses), and wait for the `ready.txt` their start script writes, since a console
  key sent before the save is up is lost and leaves every later toggle out of step.
- `uv run tools/peek.py <out.png> <images>...` composes what one visual check needs into one small PNG and prints its
  Read cost. `--crop X,Y,W,H` cuts every input the same, `--zoom N` scales pixel art, `--git REV` puts each file's
  committed version first, and `--changed` keeps only the regions that differ, before over after. Look at shots and
  sprite sheets through it instead of reading whole files, and never read an unchanged image twice.

## Windows build

- `tools/windows_build.sh [run id]` builds jgrpp's committed HEAD for Windows on GitHub Actions in the private repo
  `seherv/openttd-alive-windows` (about 50 minutes) and zips it into `play/openttd-alive-windows-<hash>.zip` with the
  base sets, the play sets from `~/.local/share/openttd/newgrf`, `openttd.cfg` and `play.bat`. A run id only packages.
- The zip's top folder holds the game's licence and credits, where its Help window looks, and `licences/` ours.
- The repo gets a snapshot commit, since the jgrpp clone is shallow. It drops `.ottdrev-vc` and the upstream
  workflows, and its `.ottdrev` holds the Linux build's revision string, so the two builds join each other's games.
  The workflow is `tools/windows/windows.yml`.
- The push goes over HTTPS with the gh login, which needs the `workflow` scope, since the SSH agent refuses to sign
  from a shell with no prompt.
- The Windows build's `windows.h`, reached through the network headers, makes `far`, `near` and `FAR` empty and
  `WINDING` a number, so never name anything after a Windows macro. The script refuses a push while a header uses
  one, since a header carries it into the network files. A `.cpp` file fails only if it reaches `windows.h`.
- MSVC gives `INT8_MAX`, `UINT8_MAX`, `INT16_MAX` and `UINT16_MAX` their small types, so `std::clamp`, `std::min` or
  `std::max` mixing one with an `int` needs `<int>`. Only the Windows build fails on it.
- MSVC refuses a narrowing brace init that GCC lets through, such as `TownID town{uint_value}`. Use `TownID(value)`.
- MSVC stops constant evaluation at a step limit, raised to 16777216 in `cmake/CompileFlags.cmake` for the diagonal
  road table check in `roadveh_cmd.cpp`, which clang needs about 4M steps for (`-fconstexpr-steps`). Raise it again
  if a `static_assert` fails only on Windows with `evaluation exceeding step limit`.

## Money and benchmarks

- `peep_bench.sh <work dir> [map bits] [town count 0-3]` times one new map and its 16 months apart, with our build and `jgrpp-stock`.
  Both it and `regress.sh` take stock from the main checkout, so they run from a docs worktree too.
- Profiling a test run with `perf` and reading its stacks: [profiling.md](profiling.md).
- `moneytest/run.sh <work dir> [months]`: the `MoneyTest` AI on a new 512 map with our road vehicle and train sets (make
  both first) builds the money table's road trial of 4 box trucks and its train line of 2 Gravitas with 4 hoppers, logs
  prices, engines and pay, and times the trucks on goods and one train on coal. No stop takes either, so each load is a
  transfer. `moneytest/check.py <work dir>` checks them against DESIGN.md Money and figures.py, and prints each trial's
  total and each timed vehicle's year of pay against its running.

## Road tests

- `motorway_show`, `diamond_show`, `peel_show` and `roadlights` start from `scene_map` (testlib.sh, `scene_map.py`):
  a 256 heightmap flat and dry at height 3 with a pocket at height 2 on tiles 216 to 243 of both axes, where
  `max_town_heightlevel = 2` puts the one town. A world generation change cannot move land, water or a town onto
  their scenes. A new scene stays out of that corner.
- `uturn/run.sh <work dir> [months]`: the `TurnTest` AI builds a road or tram stretch for each U-turn case. `TURN_PENALTY` sets `pf.yapf.road_reverse_penalty`. `uturn/check.py <work dir> [before dir]` fails on a turn its case forbids or a missing one, and compares trip times with an older run.
- `layby/run.sh <work dir> [months]`: the `LayByTest` AI builds 10 lay-by rows (free road, a loader that fits, callers
  queueing, a full 1-tile lay-by, a semi in 1 and 2 tiles, one beside a lit T, a bus turning back, both sides loading, a
  next order at the same stop), ends loaders' full loads after set ticks, logs trips, pull-outs and turns, and ends in
  `save/laybytest.sav`. `layby/check.py <work dir>` fails on a stuck vehicle, a backstop, a slow pass or no reload in
  place. The sync test on that save needs a frozen build with `LayByTest` in its `ai/` and
  `1 peeps_drivers waive` in `SYNC_STEPS`, since the run's waiver is not saved, so vehicles keep waiting for crews
  until month 1.
- `roadlights/run.sh <work dir> [months]`: the `LightTest` AI builds 16 light scenarios and ends in
  `save/lighttest.sav`. `LIGHTS=0` leaves them unlit, `ROAD_SIDE=left` drives on the left. `roadlights/check.py <work
  dir> [unlit dir]` fails on any fault it counts and compares trip ticks with the unlit run. The AI idles in a loaded
  game, so the sync test and shots use a frozen build with `LightTest` in its `ai/`. The sync test also needs
  `1 peeps_drivers waive` in `SYNC_STEPS`.
- `walkzone_show/run.sh <work dir> <binary>`: the `WalkShow` AI builds the walk zone scene east of a town (a bus stop
  beside a railway with a level crossing and a road bridge, a rail station, a lorry-only stop, a canal) and ends in
  `save/walkshow.sav`. `walkzone_show/shots.py <scene dir> <binary> <out dir>` (`SHOT_DISPLAY`, Xvfb started first)
  shoots the coverage and town overlays, the build preview in each awkward spot and the overlay after clearing the
  crossing and the bridge. A house's blue or red outline hides under the building at normal zoom, so town shots use 2x.
  The scene also holds a mixed station, a rail platform with a bus stop joined 3 tiles south.
  `walkzone_show/walks.py <scene dir> <binary> <work dir>` lights the bridge road's T junction and checks walks through
  `peeps_walkzone walk`: the mixed station read from its bus part, tiles across the railway reached the long way, the
  lit junction pressed both ways, and tiles across the railway in straight reach that the zone misses.
- `walkzone_show/diagonal.sh <work dir> <binary>`: walk zones on diagonal pieces, one block per piece shape with a bus
  stop and houses (`diagonal_scene.py`), each house checked in or out of its zone, a paved run laid and taken up in a
  zone. Pave lasts until a road's tile loop, so it all runs in one tick. `diagonal_shot.sh` shoots its save in the GUI.
- `roadset/diagonal_show/run.sh <work dir> <binary>`: `peeps_diagroad` lays a Road N-S run, an E-W run, an E-W
  pair, spur G and run T on a dry area of a new 256 map, tries each refusal and slope case, and lays 4 runs into a
  town, then grows it. The `DiagonalShow` AI runs buses both ways on each run, semis over the pair and a tram
  beside spur G, and logs stuck ones. Line T times run T against line S's staircase. On 1 March the console takes up
  spur G's end piece next to a posed bus, which then turns back at the open end, and on 1 April lays it next to
  another. A bus held on the pair queues the rest, `peeps_diagroad break` stops a vehicle on a piece, and the AI
  reverses buses on run B and on the pair. It ends in `save/diagonal.sav`, which it reloads to compare the piece
  counts. `SCENE_X=-1` only finds an area and lists the towns.
- `roadset/diagonal_show/bends.sh <work dir> <binary>` lays every diagonal join kind on a scene map in 5 blocks
  (grass, lights, trees, snow, barren), checks each case's `ends` and saves `save/bends.sav`, paused for shots.
  `bend_shots.sh <work dir> <binary> <out dir> name:x:y:zoom[:night]...` shoots its views on its own Xvfb, and
  `SHOT_SAVE=oneway` shoots `oneway.sh`'s save ([roads-diagonal-tests.md](roads-diagonal-tests.md)).
- `roadset/diagonal_show/stubs.sh <work dir> <binary>` lays every junction whose run stops open on its tile, one
  piece past its joint or both (92 cases, named in `views.txt`) on grass and paved blocks, then `stub_drags.scr`:
  drags that must leave a road tile at their start or end alone, one-way ones too, drags that must put their piece
  in place of a road's last tile (a half end, a one-way end, a town's, the drag's far end) and a run bending into
  the tile before a lay-by stop. It checks `ends`, `info` and that no stub takes a crosswalk, and saves `save/stubs.sav`
  (`SHOT_SAVE=stubs`). It runs under `peeps_diagroad nubs keep`, since play takes those stubs up.
- `roadset/diagonal_show/cobbles.sh <work dir> <binary>` lays 5 diagonal scenes in town 0's old centre (bends into X
  and Y, a side street, a lit junction, a run across the zone edge) and saves `save/cobbles.sav` for `bend_shots.sh`
  with `SHOT_SAVE=cobbles`. Its header lists the tiles.
- `roadset/join_check.sh <work dir> <binary>` lays the pair caps, an open pair and a stock road reference
  (`join_layout.py`). Shot but not counted: a run open onto a straight road and onto a motorway, a one-tile and a
  two-tile run with a road onto one end and nothing past the other (`tip_one`, `tip_two`, `tip_one_grass`), a lone piece
  open at both ends (`tip_lone`), a straight's tile with one piece open at its far end (`tip_junction`), and runs across
  raised vertex lines so each piece stands on each slope it takes (their `info` lines in `m1.txt`). It shoots each at
  1x, 2x and 4x with `peeps_vehshot` on Xvfb `:68` (`SHOT_DISPLAY`), and `join_seams.py` counts greys at tile edges with
  no like grey across, against a floor on mid-tile lines, plus 4x flat runs longer than stock's and 4x gaps, ground one
  or two pixels wide with road on both sides, which stock has none of. Grain still gives the
  stock reference seams, so compare counts before and after a change, never against 0. Marked pictures go to
  `screenshot/seams_*.png`. A screenshot cannot be read back to materials, since OpenGFX's ramps overlap: asphalt takes
  indices 2 to 9, pavement 4 to 9, the lit kerb 7 to 10 and the dark kerb 4 to 7.
- `JOIN_LABELS=<dir> roadset/join_check.sh` shoots the labelled set instead, where each pixel is its class (asphalt with
  its markings, kerb lit, kerb dark, pavement, other ground): `light_sprites.py --labels --grf <dir>/road_lights.grf`
  paints every road sprite by class, and `label_stand_ins.py <dir>` builds a NewGRF of OpenGFX's flat road sprites and
  our junctions by class (`bend_seams.py` `stock_road`). Both load only in that run's frozen copy, and the labels grf is
  built with the `--jgrpp` of the binary it runs with, since the slots follow its `sprites.h`. `join_seams.py <dir>
  labels` then counts road class pixels at a tile edge with road across but none of their class, looking along screen
  rows and columns and past a vertex into the fourth tile, and kerb holes (another class after two kerb pixels of one
  side and before a third), all in steps of normal zoom pixels, since stock roads draw doubled pixels at 2x and 4x. It
  marks them in `screenshot/seams_*.png`. The stock references count 0 at every zoom.

## Ship tests

The ship test scripts (`shippace`, `fishcrews`, `sanddredge`, `platform`, `fishfarm`, `quays`, `tugs`) are in
[tools-ship-tests.md](tools-ship-tests.md).

## Testing AIs

- `ai/run.sh <work dir> [months] [roles]`: a `PeepsAI` company per role in the comma list
  ([testing-ais.md](design/testing-ais.md)) on a new 512 map from 2020 with all 7 sets. Env vars are in its header, and
  it exits with the game's status. It needs a build with `AILine` (`PEEPS_BINARY`).

## Town sets and sprawl

`tools/townsets/` (DESIGN.md Town sets) needs `TOWNSET_WORK` (a dir with `content_download/newgrf/*.tar`), `SPRAWL_OUT` for sprawl runs and an X server on `SPRAWL_DISPLAY` (default `:77`).

- `run.sh <name> <grf line> <years>` plays a map with the 3 PeepsAI roles on `PEEPS_BINARY` or the live build, `post.sh <name> <towns>` takes a census and shots, `page.py` builds the comparison page.
- `sprawl.sh <name> <binary> <percent | years:N>` founds ITL towns on a 512 map and grows them. `sprawl_report.py`
  compares runs. `SPRAWL_SAVE` grows the towns of a saved start map, so two builds grow the same towns, under the save's
  own settings, so `SPRAWL_ECONOMY` and `SPRAWL_CREATION` do nothing there, and `SPRAWL_SHOT_TOWNS` picks the town IDs
  to shoot. `SPRAWL_CREATION` adds `[game_creation]` lines, `SPRAWL_START` game start lines. `SPRAWL_MONTHLY` lines run
  at each month's top from the first, since peeps set every founding size on the first tick. Unserved towns stay at
  their founding size, so a years run sets `peeps_needs all 1000` and `peeps_founding all 1000` there to grow them. `SPRAWL_GRFS`
  names more NewGRF files loaded after ITL Houses, such as the road set.
- A GRF line without parameters sets them all to 0, and CET then keeps the vanilla houses. Give CET `0 1000 10000 1 1850 1`.

## World generation

`tools/worldgen/` (DESIGN.md World generation) judges the land pass by eye.

- `maps.sh <run dir> <binary> <seed>...` makes one 1024 map per seed under the user's map settings (better roads
  layout, driving on the right) and keeps its heightmap, topography and minimap shots in `shots/`, the
  `peeps_roadtypes list` road dump `roads<seed>.txt`, the `peeps_regions` text `regions<seed>.txt`, the
  `peeps_character list` dump `characters<seed>.txt` and the pass's
  `Land pass:` timing line. `WORLD_CFG` lines (`<section> <key> <value>`) override a setting, `WORLD_DEBUG=2` logs each
  town's skeleton and strips, `WORLD_SAVE=1` saves each map, `WORLD_CENSUS=1` writes `peeps_roadruns census` to
  `census<seed>.txt`, `WORLD_SETS=1` generates with ITL Houses and our industry, house and road sets. Shots need SDL, so start an Xvfb on `WORLD_DISPLAY` (default `:79`) first: the null
  video driver never takes a screenshot.
- `uv run characters.py <run dir> <seed> <out png>` draws a `maps.sh` run's towns over its shaded relief, a disc per
  town in its character's colour sized by residents, with a legend of each character's count and share, and prints
  the shares. It judges the character shares ([town-character.md](design/town-character.md)).
- `uv run roads.py <run dir> <seed> <x> <y> <out png> [--reach N] [--scale N]` draws one town's roads from a `maps.sh`
  run over its dimmed minimap: streets grey, main roads orange, company roads white, green strips outlined in green.
  A diagonal piece draws as one stroke between the two edges it meets, from the `roadtile` line's piece bits.
  x runs across and y down, not mirrored.
- `uv run relief.py <out dir> <heightmap png>...` renders shaded relief named `<run dir>_<seed>.png` and prints each
  map's water, plains and high shares. `--peak` fixes the white level across maps, `--shrink` scales down a 2048.
  `--water` paints water from the topography shot beside each heightmap, so rivers above sea level show.
- Both shots mirror the map in x: picture pixel x is tile x `W - 1 - x`, pixel y is tile y.
- `regions.sh <run dir> <binary> <save>...` plays each save to the next month and writes `peeps_regions` (the
  industry region bits per tile, each industry's region and island crew, the station rings) to `<save name>.bits` and
  `.txt`. The dump reads the regions from the land, so the new build classifies an old build's saves too.
- `uv run regions.py <prefix>... [--out <png>]` prints per industry type how many stand in their region and the
  island crews' jobs and output against the mainland ones, and draws the first dump: x across, y down, not mirrored.
- The run log's `Land pass river N:` lines give each main river's mouth (or where it joins a river), head, narrowest
  width, fords and whether a ship sails from the sea to its head, or the first tile it cannot reach. `Land pass rivers:` counts the tiles placed.
- The pass computes in floats, so one seed may give another map on another OS or compiler. That never desyncs, since a
  server sends the map to each joining client.

## Scouting pages

- `industrysets/page.py` (`INDSETS_WORK=<dir>`) builds the industry scouting page from `urls.txt`. `bugfarm_sprites.py` and `greenhouse_sprites.py` hard-code hand-measured grid and mask numbers, so a new picture needs new ones.
- `vehiclesets/` (DESIGN.md Vehicle set). Build `industryset/` first, since it loads from there.
  - `PEEPS_BINARY=<frozen build> uv run scout.py run <work dir> <set>...` buys every model of each set into depots in 2100 and logs figures. `scout.py years` logs each model's years sold. `scout.py shots` shoots the depot windows on Xvfb `:81`. `page.py <work dir>` writes `vehicle_scouting.html`.
  - A set tar missing from content download comes from `SCOUT_TARS`, which `scout.py fetch <new dir> <set>...` fills from BaNaNaS.
  - 2cc Wagons in NML turns the base trains off, and a rail type comes only with an engine, so its run loads 2cc's GRFs first and the page drops them by ID.
  - `shortlists.py` holds the picks by mode. page.py stops when a name matches no model or several.

## Gemini art

Mockups, redraws, cuts and in-game checks of generated art are in [tools-gemini-art.md](tools-gemini-art.md).

## Headless testing gotchas

- `-c <dir>/x.cfg` makes `<dir>` the personal dir, and its `scripts/game_start.scr` runs on a new game and a load. A dedicated server runs it too and logs to its own log.
- `schedule on-next-calendar-month` and `exec` resolve from the base dir (`scripts/foo.scr`). `script <file>` logs relative to the process cwd. A month chain stops silently at the first missing `mN.scr`, so regenerate the whole chain.
- `-v null:ticks=N`, or `null:until_exit` plus `quit`, runs unthrottled. The null driver counts as no GUI, so a new game has no player company (`cargodest_testnet` makes one).
- A client's `on_client.scr` runs at connect, before the map. "Missed frame for sync-test" on about a third of checks is not a desync.
- A scheduled `save` saves partway through a tick, so its load drifts from the unbroken run. Test determinism with a server and a joining client. Only the in-memory dump of a save pauses the game.
- On the 1024 standing map, a second `save` within a few thousand unthrottled ticks of the first finds the first
  still writing and writes nothing, though it prints "Map successfully saved". Make one save a run.
- `stop_ai` deletes the AI's company with its stations.
- `merge_companies` away from the local company asserts at the next input loop, so merge into the local company (company 1 on the standing save).
- Aircraft orders need `ONSF_STOP_EVERYWHERE` and `OrderStopLocation::FarEnd`.
- Past 30 news items, People items older than 60 times `gui.news_message_timeout` days drop out, so news tests set it to 255.
- `standing.sav` keeps day length 76. At day length 1 a peep day lasts about 19 game months, at 76 a month is about 3.9 peep days. A dedicated server can set 1, so a month passes in a minute.
- In a save with no peeps data, peeps board only after the vanilla passengers waiting at their station leave, which takes weeks.
- After moving a `FlowStat` out of a `std::optional`, `reset()` the optional, since `ChangeShare` asserts on the empty stat left inside.
- Plain `git diff` runs difft and the rtk hook. Use `git diff --no-ext-diff --output=<file>` for a patch.
- Kill and wait by PID: `pkill -f` and `pgrep -f` match the invoking shell. Start a game as `(cd dir && exec game) &`, since `cd dir && game &` leaves `$!` on a subshell. Under SDL only SIGKILL ends the game.
