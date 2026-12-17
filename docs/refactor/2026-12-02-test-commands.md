# Refactor round 2026-12-02: test-commands region

The hidden test console commands in `jgrpp-refactor/src/peeps/`: `peep_test_console.cpp`, `peep_console.{cpp,h}`,
`peep_reach_console.cpp`, `peep_line_console.cpp`, `peep_roadruns_console.cpp`, `peep_airport_console.cpp`,
`peep_pose_console.cpp`, `peep_quay_console.cpp`, `peep_dredge_console.cpp`. No save format change.

Commits on `refactor`, on top of `27bfef181e`:
- `5a5eff51b5` Share one PEEPS_TEST hook and the tile, company and vehicle type parsers across the console files
- `69936e017a` Write LINE_DAY_MINUTES where peeps_line spelled out a day in minutes
- `42cdb3b01c` Delete 28 test commands and 4 subcommands that no script or page calls

Counts in these files: 145 registered commands before, 117 after. Subcommand words, as the sweep script counts the
`== "word"` tests inside each command, 546 before and 523 after. The diff removes 1719 lines and adds 110, 1609 net.

After the sweep the round's driver put back five of the 28 commands in `fcfcee4450`: `peeps_indwin`,
`peeps_vehwin`, `peeps_landinfo`, `peeps_paywin` and `peeps_settingswin`. No script calls them, but a window shot
types them by hand. That leaves 23 removed and 122 registered, about 1,500 lines net.

The closing review found a sixth with a caller: `houseset/test/run.sh:64` types `peeps_recolour 804` and
`houseset/test/check.py` reads its line, so the store test stopped at "shot.txt has no recolour map". The sweep's
search had not reached `houseset/test/`. It is back in `97f29c55c8`, which leaves 22 removed and 123 registered. A
search of every set folder, `art/`, `tools/` and the docs for the other 22 names finds no caller.

## Findings

Severe 0, small 7, all fixed.

- [x] Dead commands, `peep_test_console.cpp` registrations. 28 commands with no caller in `tools/`, the set folders,
  `docs/` outside `docs/refactor/`, AGENTS.md, DESIGN.md, REDESIGN.md or TODO.md. Each build compiled about 1500
  lines nothing ran. Small, general. Deleted with their `CC_HELP` text and the helpers only
  they used (`PrintTownDaily`, `PrintStationDaily`, `PrintFoodBalance`, `FactoryRatio`, `PeepDaysPerMonth`, `SupplyOf`,
  `TableSize`, and the sunk tunnel test line: `SunkTestLine`, `_sunk_line`, `SunkSiteTileFree`, `SunkTwinSiteFree`,
  `FindSunkTestSite`, `SunkLineOptions`, `LaySunkTestLine`, `TrySunk`, `FindSunkPair`, `BuildSunkTestLine`,
  `PrintSunkPrice`, `ProbeSunkTestLine`, `TrySunkBreaks`). `SunkTestEngine` stays, a rail command still uses it.
  Removed: `peeps_accepts`, `peeps_amount`, `peeps_capacity`, `peeps_cargoplanes`, `peeps_causes`, `peeps_commuters`,
  `peeps_daily`, `peeps_errands`, `peeps_foodscale`, `peeps_groceries`, `peeps_halves`, `peeps_homes`, `peeps_indwin`,
  `peeps_landinfo`, `peeps_lost`, `peeps_paywin`, `peeps_recolour`, `peeps_riders`, `peeps_settingswin`, `peeps_shares`,
  `peeps_sites`, `peeps_spawnind`, `peeps_stationrating`, `peeps_stops`, `peeps_sunk`, `peeps_supplies`,
  `peeps_triads`, `peeps_vehwin`.
- [x] Dead subcommands, `peep_test_console.cpp` `ConPeepsVan` and `ConPeepsStore`. `peeps_van release` (40 lines) and
  `peeps_store use all`, `far all` and `far <town>` (timing probes from the store work, 100 lines) had no caller and
  no docs line. Small, general. Deleted, and both `CC_HELP` strings no longer offer them.
- [x] The `PEEPS_TEST` reader was written out 6 times in these files (`peep_test_console.cpp:179`,
  `peep_airport_console.cpp:55`, `peep_line_console.cpp:70`, `peep_pose_console.cpp:36`,
  `peep_roadruns_console.cpp:56`, `peep_reach_console.cpp:99`). A change to how tests unlock commands had 6 places to
  miss. Small, general. `IsPeepTestEnabled`, `ConHookPeepsTest` and a new shared `ConHookPeepsTestNoNetwork` now live
  in `peep_console.cpp` beside `ConHookPeepsNoNetwork`, declared in `peep_console.h`. Every file in this region
  registers through them, and the unused `<cstdlib>` includes went with the copies.
- [x] Parser twins. `peep_airport_console.cpp:92` `TileArgument` copied `ConsoleTileArgument`, `ParseVanTile` in
  `peep_test_console.cpp` wrote the same bounds check again, `VehicleTypeArgument` lived in both
  `peep_line_console.cpp:136` and `peep_test_console.cpp:7637`, and the company-from-1 parse was written inline in
  the airport, quay and dredge consoles and in `peeps_line routes`, `list`, `depot` and `passdepot`. Small, general.
  `ConsoleTileArgument`, `CompanyArgument` and `VehicleTypeArgument` are now one each in `peep_console.{h,cpp}`.
- [x] ActAs twins. `AirportActAs` (`peep_airport_console.cpp:66`), `LineActAs` (`peep_line_console.cpp:86`) and the
  quay console's two backups copied `ActAs` without its destructor, which flushes the signal updates a command leaves
  pending. Scenario: `peeps_line depot <company> rail`, `peeps_line convert` or `passdepot` lay rail as an AI company,
  and the pending updates run later, under whichever company is current then. Small, test runs only.
  All three now use `ActAs`. One more difference: `ActAs` makes the company local only when it is valid, so a station
  owner of `OWNER_NONE` no longer becomes the local company for a refusal's text.
- [x] `peep_line_console.cpp:922` and `:924` wrote `24 * 60`, and `:1026` `2 * 24 * 60`, where `LINE_DAY_MINUTES`
  stands. Small. Replaced.
- [x] `peep_console.h`: the doc comment of `BuildTestAirportNear` sat above `ActAs`, so `ActAs` read as the airport
  search and the search had no doc. Small. Moved back to its declaration.

Robustness, from the lists only: every `argv[k]` read for k of 2 or more that comes before a size test in its own
condition sits under an outer size test (checked at each site), and every parsed number used as an index
or pool id is bounded or checked first (`peeps_stwords` ideas, `peeps_line strip` rows, `peeps_council` riders, the
peep index reads). No crash found to fix.

## Swept

- Every registered command in the 9 files against the caller corpus (scripts, set folders, docs, AGENTS.md, DESIGN.md,
  REDESIGN.md, TODO.md), with dynamic names checked too (`peeps_{`, `"peeps_" +`): none found.
- Every `== "word"` subcommand test inside each command, first by script lines naming both the command and the word,
  then by any file naming both.
- The `PEEPS_TEST` readers, the argument parsers and the act-as helpers across the 9 files.
- `argv[k]` reads ahead of their size test, and parsed numbers used as indices.
- The game functions the deleted code called: each still has a caller outside the console files.

## Skimmed

- The bodies of the kept commands, only where a list hit pointed (store, van, depots, wear, line, airport, quay, dredge,
  walkers, reach).

## For another region

- `peep_farm_console.cpp:36` (peer owned) still reads `PEEPS_TEST` itself. It should drop its reader and register
  with `ConHookPeepsTest` from `peep_console.h`.
- `road_light.cpp:490` and `:501` read `PEEPS_TEST` beside `PEEPS_ARMS_CHECK` and `PEEPS_ARMS_CACHE_LIMIT`. Using the
  shared reader there would make game code include the console header, so it is no plain swap. Left as is.
- No game function lost its last caller with the deletions.

## Held

None.

## Picks

- The shared hooks live in `peep_console.cpp`, which every build has, rather than in `peep_test_console.cpp`, so the
  smaller console files no longer depend on the big one for their hook.
- `CompanyArgument` returns `CompanyID(*number - 1)` directly instead of `Company::Get(...)->index`, the same value.
- `peeps_line human`, `play` and `convert` keep their inline company parse, since they print the typed number back.
- Kept `peeps_councilwin` and `peeps_break` whole with their uncalled words, since test-commands.md names both as
  tools typed by hand.

## Docs touched

- `docs/test-commands.md` lines 3 and 4: the file list named 4 console files of 11, now it names the main file, the
  others by pattern and the shared hook.

No line in `docs/test-commands.md` or `docs/test-command-gotchas.md` named a removed command or subcommand.

## Checks run

- Build: `tools/build.sh` on `jgrpp-refactor`, no warnings in the console files.
- `tools/same_test.sh` against the frozen base: `compared 6 months (same)`, `ok a and b match`.
- `PEEPS_BINARY=.../jgrpp-refactor/build/openttd tools/play_test.sh <scratch>/play 3 76`: `ok play: 3 months, checks ok`.
- Hook: one start script on the standing save for 10 ticks calling `peeps_digest`, `peeps_airport noise`,
  `peeps_line routes 2 road`, `peeps_vehpose`, `peeps_roadruns towns 2`, `peeps_reach`, `peeps_quay ships` and
  `peeps_dredge info`. With `PEEPS_TEST=1` each answers. Without it each prints `Command '<name>' not found.`
- Parsers, same script on base and new with `PEEPS_TEST=1`, good and bad arguments for the tile parser
  (`peeps_airport tile`, `peeps_van map`), the company parser (`peeps_depots hq 2`, `9`, `0`, `peeps_line routes 7`,
  `peeps_dredge 0 price`, `peeps_quay 9`), and the vehicle type parser (`peeps_line routes 2 boat`,
  `peeps_wear servint 2 road` and `boat`). The printed lines match but one: the `peeps_van` usage text, which no
  longer offers `release`.
- `tools/quays/run.sh` (covers `peeps_quay` and `peeps_airport` with `ActAs` and the shared company parser): game exit
  0, `tools/quays/check.py` exit 0.
- `tools/shipdepth/run.sh <dir> 12 dredge` (covers `peeps_dredge`): game and reload exit 0, `dredge_check.py` exit 0.
- `peeps_line`: its only script is `make_standing.sh` (`peeps_line human`, unchanged code), and a standing save
  rebuild is no cheap check. The probe's `peeps_line routes` lines match base.
- `peeps_van`: its scripts (`tools/roadset/diagonal_show/vans.sh`, `van_reach.sh`) are shows on a display. The probe's
  `peeps_van map` lines match base.

## Left open and why

- `peep_test_console.cpp:901` (base line) also writes `24 * 60`. The brief named only the line console, and the test
  console has no `LINE_DAY_MINUTES` include today, so it stays.
- Subcommand words with no caller and no docs line, kept because each is a word in a small selector or a hand tool
  rather than a body of its own, or deleting it would leave a game function with no caller: `peeps_news acceptance`,
  `economy`, `power`; `peeps_missed mine`, `wishes`; `peeps_council diesel`; `peeps_stores close`;
  `peeps_foundstore wild`; `peeps_motorway stopremove`, `stoprun`, `truckrun`, `truckstop`; `peeps_wear desc`,
  `summary`; `peeps_setstock pace`; `peeps_festival now`; `peeps_walkers stage` (the only caller of `StageWalkers` in
  `peep_walker.cpp:282`); `peeps_reach scan` (`RunReachScan`); `peeps_townwin authority`; `peeps_line auto`, `cond`,
  `ctrl`, `dep`, `firstplatform`, `insertfrom`, `nonstop`, `plainrail`, `regroup`, `unshare` (order and strip edit
  words the line window tests type); `peeps_corridor protect` (the corridor area is a peer's this round). The
  sweep's lists are in this page's history, the next pass can take any of them with one look each.
- About 40 commands in `peep_test_console.cpp` still parse a tile inline as two `ParseArg<uint>` and a map bounds test
  instead of calling `ConsoleTileArgument`, and about 8 parse a company inline. Each is correct. Converting them is a
  mechanical pass over many hunks of the file other branches add commands to, so it waits for the split below.
- The big file split. `peep_test_console.cpp` (about 9,900 lines now) falls into families that share helpers only
  inside themselves: councils (`peeps_council`, `councilwin`, `missed`), company staff (`peeps_depots`, `drivers`,
  `van`, `stations`, `wear`), roads (`peeps_motorway`, `diagroad`, `lights`, `walkzone`, `walkers`, `laybys`, `yards`),
  food and stores (`peeps_store`, `stores`, `foundstore`, `feed`, `setstock`, `sold`, `spoil`), water
  (`peeps_shipdepth`, `depth`, `tugs`, `crewboat`, `platform`), and the test lines (`peeps_workline`, `foodline`,
  `cargoline`, `paxline`, `satline`, `indairport`, `trainline`). Each would move to its own
  `peep_<family>_console.cpp` with a `RegisterPeep<Family>Commands`, as line, airport and reach already did, once the
  branches that add commands to the file have merged.
