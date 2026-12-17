# openttd-alive

People simulation mod on JGR's Patchpack, for the user and one friend. The game is set in continental Europe: traffic
drives on the right and money shows in euros (user, 2026-10-22), so diagrams, art prompts and real-world sources follow
continental roads and signs. No real games exist until the mod is finished (user, 2026-10-08), so no design needs a
fallback for the vanilla economy or games without our sets. Old saves matter only as test saves: keep the version
defaults they load with, rebuild a test save, write no repair code. Stock AIs are not welcome (user, 2026-11-16): the
game moved too far from them, we write our own later, and nothing keeps them working. Tests run our own `PeepsAI`
(`tools/ai/PeepsAI/`) as traffic only, never a pass or fail check.

Docs: `docs/systems/` holds one page per system (industries, town needs, town life, council, vehicles, world
generation) with the rules in force, which win over the decision pages it lists. Read it before a design question in
its area, and update it when a rule changes. DESIGN.md (decisions, system pages first) and REDESIGN.md (UI decisions)
index one page per line under `docs/design/` and `docs/ui/`. Code comments cite `DESIGN.md <Section>`: find it with
`grep -ril "<Section>" docs/design`. TODO.md (open discussion checkpoint), features.html (the user's checklist, update
its `FEATURES` table when a stage is done or a decision moves an item). Read a page before changing its area:
- `docs/peeps-code.md`: index of the peeps pages, units, money and wear, cargo trips and destinations (routes,
  `RouteFinder`, `planned_via`).
- `docs/peeps-towns.md`: sprawl, houses, demand, leisure, mood, news, needs loop, groceries, stores.
- `docs/peeps-industry.md`: crews, power, freight share, unload orders. `docs/industry-sizes.md`: sizes, growth.
- `docs/peeps-roads.md`: walkers, lay-bys, yards, U-turns. `docs/sets.md`: our NewGRF sets' build rules, art pipelines
  and tests.
- `docs/roads-diagonal.md`: diagonal road pieces, map bits, commands, look and links to their driving and junction
  pages. Read before changing a road path that can meet one.
- `docs/peeps-save.md`: what each chunk saves, the `XSLFI_PEEPS` version rule, the timer wheel. Read before changing a
  save chunk or bumping `XSLFI_PEEPS`.
- `docs/peeps-vans.md`, `docs/peeps-cars.md`: company vans, peeps' cars. Read before changing one or code that skips it.
- `docs/peeps-drivers.md`: drivers of company vehicles (crews, rosters, hiring, reliefs, status line). Read before
  changing them or a vehicle's start check.
- `docs/peeps-fuel.md`: company fuel, burned by distance from set badges. Read before changing it, a vehicle type's
  distance count or a set's running cost.
- `docs/walk-zones-lights.md`: walk zones, walks with no stop, back houses, passages.
- `docs/road-lights-code.md`, `docs/road-lights-room.md`: traffic lights. Read before touching `src/road_light.*`.
- `docs/lines-code.md`: lines (files, groups, shared orders, windows, `LINE` chunk).
- `docs/lines-departures.md`: departure claims, riders, empty runs, depot idling. `docs/lines-on-call.md`: freight on
  call. `docs/freight-book-code.md`: what is on its way to each buyer, load cap, waits without a line.
  `docs/lines-timetable.md`: a line's plans by kind of day, riders by hour, needs N, leg times.
- `docs/lines-both-ways.md`: a loop line run both ways (other way's rows, the ways, names).
- `docs/line-replace.md`: Replace fleet, the depot a train picks for its replacement, a train's depot search.
  `docs/line-supply.md`: a freight line's supply and piling rows and their Set times fix.
- `docs/test-commands.md`: where each hidden test command runs (usage is in its `CC_HELP` string).
  `docs/test-command-gotchas.md`: their quirks, read before a test calls one.
- `docs/launcher-code.md`: launcher, server program, releases.
- `docs/tools.md`: test scripts, env vars, the standing save, scouting pages, Gemini art tools, headless gotchas, Windows
  build. Read before a `.scr` script or headless run.
- `docs/airports-{code,joining,planes,atc,look,rest,diagonal}.md`: modular airports, read the page for your part.
- `docs/ports-code.md`: berths, one ship per dock, the rest at anchor. Read before changing a ship's arrival, braking or
  path to a dock.
- `docs/worldgen.md`: `src/worldgen/` (land pass, towns, town skeleton). Read before changing world generation.
- `docs/water-depth-code.md`: water depth, its `WDEP` chunk and generation pass. Read before changing a site that makes
  water.

## Repos and builds

- This folder is a git repo, branch `main`: docs, `tools/`, `art/` and the sets. `jgrpp/` and `jgrpp-stock/` are
  separate repos, ignored here. Several sessions share this repo and index. Commit your own files by pathspec. A file
  both edit (TODO.md, DESIGN.md, AGENTS.md): stage only your hunks on top of HEAD, check `git diff --cached` and commit
  with no pathspec, since `git commit <file>` takes the whole working copy.
- Both repos are public: no key, artifact link, home path or personal detail in a file.
- One build agent at a time on `jgrpp/` or the test scripts in `tools/`, since they share one checkout and `build/`.
- A second session's jgrpp work runs in its own worktree (`git -C jgrpp worktree add ../jgrpp-<name> -b <branch>
  peeps`), built by `tools/build.sh <dir>`, tested through `PEEPS_BINARY` and `UI_SHOT_BINARY`. The session that merges
  second rebases onto the other's branch.
- `jgrpp/`: shallow clone of JGRennison/OpenTTD-patches, branch `peeps`. One commit per item in both repos, no
  co-authors. `jgrpp-stock/` is a built upstream worktree for save checks and baseline timing.
- Build `jgrpp/` with `tools/build.sh`: RelWithDebInfo, no-LTO, lld (it cannot read GCC LTO objects). Jobs are sized to
  free memory and other builds, wait for room, and stay at most 16 on workdays (two builds at once froze the PC,
  user, 2026-10-23). A build of up to 6 files runs beside a full rebuild. The OOM killer takes builds first. ccache
  is shared between worktrees: a new build dir uses it, `BUILD_CCACHE=1` switches an older one once.
- `jgrpp/build/baseset/` symlinks the system OpenGFX, or headless runs exit silently.
- `tools/windows_build.sh` builds for Windows: read docs/tools.md Windows build first.
- Sets are plain NML built by `make`. Rerun a generator, never edit its output. After a set change, run
  `tools/play_sets.sh`, or user games never see it. docs/sets.md has the set folders, generators and per-set pages.

## Testing

- Standing tests use `tools/testbase/standing.sav`: a 1024 map from 2020 at day length 76 with our sets, human company 1
  and 3 PeepsAI companies. `make_standing.sh` rebuilds it after a change breaks old saves. A run fails if the save's
  AI does not load as saved. Each month logs `getdate`, `peeps_info`, `peeps_check` and `peeps_farm check` to
  `m<N>.txt`, which `test_logs.py` checks and compares.
- `regress.sh <dir> [sync months]`: sync, play, airport scene and bench, one line each. Run it as a job beside review.
- Size checks to the change (user, 2026-10-23): once a feature works, send one screenshot, then test it fully.
  Art or GUI alone needs no sync test. All else runs `regress.sh` at its 20 months (a peep day and a year end),
  2 minutes at 20x after the join.
- `sync_test.sh` (server plus client), `play_test.sh` (single player), `same_test.sh` (refactor proof) and
  `ui_shot.sh`: vars, gotchas, freeze and run dir rules are in docs/tools.md Standing tests. Build sets first, since a
  test copies them unchecked. Test console commands need `PEEPS_TEST=1` on every side.

## Images

- View screenshots and sprite sheets through `tools/peek.py`, never whole or twice unchanged (docs/tools.md).
- User screenshots go in `shots/` (git-ignored).

## Peeps code

- `src/peeps/`: `peep.h` holds the hooks the game calls. `peep_world.h` holds `Peep`, `PeepWorld` and the
  counters, included only by the modules, `sl/peep_sl.cpp`, the console files and `linkgraph/peep_demand.cpp`.
  `peep_internal.h` is what modules share: the schedule wheel, inline helpers, shared rates, entry points.
  Files: docs/peeps-code.md Module map. Define each file-level static once.
- Determinism: peep decisions draw from `PeepWorld::random`, never `_random`. Boarding draws routes from `_random` on
  the main thread. Each tick's digest feeds `UpdateStateChecksum`. Game state never reads what a joining client lacks or
  rebuilds differently: news maps, `bay_shift`, `bay_tile`, the awake lights. The link graph job thread never reads
  peeps or stations, so demand is copied at spawn. Sort peeps by index before walking a wheel slot or changing peeps
  along a list, since a load links them differently (docs/peeps-save.md).
- Walk zones are saved: a map write that changes how a walker crosses a tile needs a setter mark
  (docs/walk-zones-lights.md).
- Save chunks (`PEEP`, `WALK`, `LINE`, `GRNS` and the rest, files in `sl/peep_*_sl.cpp`) and `XSLFI_PEEPS`:
  docs/peeps-save.md. Event times are relative to a base tick. Load rebuilds the wheel and leaves riding peeps off it.
- Trips: `CargoPacket::peep_trip` tags peep passengers. `OnPeepCargoLost` needs a `PeepLossScope` at each cargo
  removal site, new paths included. Read docs/peeps-code.md Peep trips on cargo packets before touching cargo delivery,
  removal or sweeps.
- Freight reach: a stop reaches industries only within 1 tile. Read a stop's industries through `industries_near` or
  `StationReachesIndustryTile`, never `catchment_tiles` (docs/peeps-code.md Freight reach).
- Code that takes cargo off a vehicle outside loading calls `MarkDirty()` on the front vehicle, or a stale weight
  cache desyncs a joining client. `check_caches` in a month script finds a miss.
- Units: a cargo with multiplier `CARGO_TENTHS_MULTIPLIER` counts tenths, mail too. Convert with `WeightOfNUnits`
  (`WeightOfNUnitsInTrain` on a train), `UnitsPerBaseUnit` and the display helpers (docs/peeps-code.md Units).
