# Test console commands

Hidden test commands live in `jgrpp/src/peeps/peep_test_console.cpp` and the other `peep_*_console.cpp` files, most
behind the `ConHookPeepsTest` hook in `peep_console.h`. Each one's `CC_HELP` string gives its usage and what it
prints, so grep the source for it. This file keeps only what those strings leave out. Per-command quirks are in
[test-command-gotchas.md](test-command-gotchas.md).

A window shot opens its window with `peeps_townwin`, `peeps_councilwin`, `peeps_stationwin`, `peeps_buywin`,
`peeps_indwin`, `peeps_vehwin`, `peeps_landinfo`, `peeps_paywin` (cargo payment rates) or `peeps_settingswin` (the
settings tree with a filter typed in). No script calls the last five. They are typed by hand for a shot, so a sweep
for dead commands keeps them.

## Where they run

- Network game, and they change state only where they run, so they belong in `SYNC_STEPS`: `peeps_feed`, `peeps_spoil`,
  `peeps_setstock`, `peeps_waiting`, `peeps_asked` (with a figure), `peeps_power` (`feed`, `stock`, `pass`, `close`), `peeps_wear` (`set`,
  `due`, `servint`, `renew`, `money`), `peeps_rating`, `peeps_part`, `peeps_character` (`set`, and `found`, which
  runs the founding directly instead of posting it),
  `peeps_line` (all but `info`, `veh`, `cover`, `routes`, `waypoints`, `orders`, `riders` and `status`, which print,
  `grounds` and `shifts`, which print too, `show`, `gui`, `list`, `board`, `wheel`, `scroll` and `play`, which act on
  windows or switch the company on its side, and `fix`, `press` and `drag`, which act on a window or post its command).
- `peeps_line play <company>` (numbered from 1, as the logs' owner and company) switches the local company in single player, where `switch_company` does not exist, so
  the line window's owner-only buttons show in a shot. It runs only at load (`PLAY_START`): from a month step the
  current company is not the local one and `SetLocalCompany` asserts. `buy <line>` buys through the buy window `fix` opened,
  else at the depot given or the one nearest the line's first vehicle, and fails only when it finds neither.
- `peeps_fuel` prints anywhere, and its `tank` and `own` with litres, `haul`, `price` with a factor, `buckets` or
  `month`, `credit` with MWh, `coal update` and `mix` change state only where they run, so they go in `SYNC_STEPS`.
  Setting a tank to 0 from above leaves it dry, as a vehicle's draw would. `credit` with MWh makes the entry when there
  is none, as a first charge would. `price month` runs the market's month step on top of the real one, so the factor
  moves twice that month, and a step that moves it a tenth posts the news.
- `peeps_cars` prints anywhere. Its `hold` and `case` change state only where they run, so they go in `SYNC_STEPS`.
- `peeps_year <year>` runs the year cheat, single player only as the cheat is, so a test can check a stored date
  survives the jump (`ShiftPeepDates`).
- `peeps_containers` prints anywhere, and its `age` and `reach` change state only where they run, so they go in
  `SYNC_STEPS`, `reach` from month 2, after the client has joined. `cut <town>` cuts a side street through a house as a
  boxed town does and changes the map, so it refuses outside single player. `sleeper <town>` prints the sleeper town that
  town's growth would go to, the movers a home there would take now, the town's moves in and out and every sent home
  still to fill. The plain listing adds the sleeper steps and movers since the load, and the home tries that found
  no free plot.
- `peeps_crew` prints anywhere, and its `close` (closes at month end) and `peeps_setrate` change state only where
  they run, so they go in `SYNC_STEPS`.
- `peeps_crewboat <industry>` prints anywhere, and its `send` builds a crew boat only where it runs, so it goes in
  `SYNC_STEPS`. Its `raw` runs company commands on the platform's crew boat while it sails, without the network, to check that each
  is refused, so it goes in `SYNC_STEPS` too.
- `peeps_platform` prints anywhere, and its `<industry> field <n>` sets a platform's field only where it runs, so it
  goes in `SYNC_STEPS`.
- `peeps_fishfarm` only prints, so it runs anywhere.
- `peeps_depth` only prints, so it runs anywhere.
- `peeps_shipdepth` prints anywhere, `regions` and `path` only time. `set` changes depths only where it runs, so it
  goes in `SYNC_STEPS`, or before the AI starts in a single player start script (`tools/shipdepth/run.sh`).
- `peeps_dredge` prints anywhere with `info`, `depth` and `price`. `dig` runs the dredging command only where it runs,
  so it goes in `SYNC_STEPS` on every side (`tools/shipdepth/dredge_steps.sh`).
- `peeps_sites` prints anywhere with no argument, `check` or `room`. `found`, `grow`, `cases` and `ghost` change the world
  where it runs, so they run single player on a scratch save. `shoot` does too, and needs a screen
  ([industry-sizes.md](industry-sizes.md)).
- `peeps_farm` only prints, its `tile` clear and tree checks as cost queries, so it runs anywhere. `check` only reads
  too. `cases` founds farms and builds through the commands only where it runs, so it runs single player on a
  scratch save (`peeps_farm cases` on a copy of the standing save), never in a sync test.
- `peeps_council` prints anywhere, `stops` too. `raise`, `centre`, `riders`, `want`, `pickups`, `trip`, `unmet`,
  `freight`, `forget`, `count`, `enter` and `<town> review` change state only where they run, so they go in
  `SYNC_STEPS`. `unmet` sets an item's unmet run, so the next review gives it up and the listing shows its rest.
  `freight` takes the first cargo that is not passengers or mail. `forget` stands in for deleting a town, since
  `peeps_zones remove` refuses every standing save town that owns a station or depot. A month log reads the counters
  right after the reviews cleared them, so a forced change shows in the next month's `list`. A forced trucks item's
  limit needs a figure near the rule's, since the fee divides by it: 121 trucks through `riders` read about 31 a day
  on the standing save.
- `peeps_council bid <town> <kind> <company> <sum>`, `close <town> <kind>` and `lobby <town> <kind> <company>` run
  the tender and lobby commands as that company (from 1), so they go in `SYNC_STEPS`. `close` ends an open tender
  today. `lobby` prints the money before and after, and the listing shows each
  item's tender state, the range each company may bid and the town's lobby rest. A refusal for a company that is not
  local prints the read function's text, since the command encodes its figure only for the local company.
  `pickups <station> <company> <count> [minutes]` with minutes counts them as waited that long, for a waits holder.
- `peeps_council sponsor <town> field|allotments <company>` and `sponsor_age <town> <company> <reviews>` go in
  `SYNC_STEPS`. The town listing shows each company's aim and lift, and each site's months left and land info.
  `peeps_news councils` prints the Councils news, `peeps_news people` the Town people news.
- `peeps_council sponsor <town> district <company> <station>` goes in `SYNC_STEPS` too. The listing adds the
  district's centre, homes of 12, reviews left and homes money paid. `grows <town> on|off` lifts every peep hold on a
  town's homes, its site cap included, and the hold on a town no station serves, for saves where no town grows. It is
  not saved and changes state where it runs, so it goes in `SYNC_STEPS` and again after a reload. `band <town>`
  prints the roads in the satellite band where a drive-through stop fits, for `peeps_motorway try stop`.
  `peeps_grow <percent> <town>` then drives the steps.
- `peeps_council sponsor <town> industry <company> <type>` goes in `SYNC_STEPS`. It prints the site, the fund price,
  the council's share, the price and the money. The listing adds the industry, the share paid and the town's rest.
  `sponsor_remove <town> <company>|water|close` takes the town's co-funded industry. Given a company, it clears the
  industry with the magic bulldozer. Given `water`, it clears it as a flood does. Both print every company's money.
  `close` marks it for the game's closure at month end. It goes in `SYNC_STEPS`. `sponsor_age` ages an industry
  record too. A merger is `merge_companies 1 <company>`. A company gone with no buyer is `stop_ai <company>`.
- `peeps_council clear` clears houses as the company given, so it goes in `SYNC_STEPS`. Each line prints the town's
  estimate beside the company's and the charge.
- `peeps_councilwin` opens council, tender and Councils windows on the side that types it, so it runs anywhere. Each
  call prints the window's place for a shot crop. `pick` scrolls that side's main view and prints the outlined area,
  so a test can bulldoze the industry a row points at. `clear` picks the dynamite and prints every old centre
  outlined. A bid, lobby or sponsor clicked through it posts as the local company, so it goes in `PLAY_START`.
- `peeps_missed` works the Problems window on the side that types it: `open`, `people` (a click on a Needs window
  row), the filters, `row`, `close` and `hover` change that side's GUI alone. `list`, `count`, `check`, `time` and
  `state` only read. `cases` and `clear` change the miss store, so they go in single player alone.
- `peeps_corridor` prints anywhere (`list`, `towns`, `multi`, `tile`, `estimate`). `buy`, `cancel`, `bulldoze`, `clear`
  and `bighouse` change state only where they run, so they go in `SYNC_STEPS`, or in `SYNC_START` before the client joins.
- Companies 2 to 4 on the standing save are AIs, and an AI may not buy a house towns may not remove (`tile` prints
  `town protected 1`), as a bulldozer may not, so a test of one runs as company 1 or `peeps_line human <company>` first.
- Anywhere: `peeps_depots`, whose `based` runs the recount's counting pass without saving it, `marks`, `clear`,
  `workers` and `roster` (any company site's roster by tile) only read, and whose `win` and `hq win` open the depot or company window on the side that types it. Its
  `sell`, `staff` (sets a depot's workers), `hq build` and `hq remove` (deletes an AI company as at bankruptcy, the
  only way an HQ comes down besides a move) change state only where they run, so they go in `SYNC_STEPS`. Each depot
  line ends its workers with `van drivers N`, the van crew the depot's staff tooltip counts.
- `peeps_drivers` `veh`, `roster`, `bases`, `crews` and `out` print anywhere. `late`, `cut`, `cutsite`, `uncut` and `waive`
  change state only where they run, so they go in `SYNC_STEPS`. `waive` lets every vehicle leave without its crew. The
  set line checks, the vehicle game line-ups, the road tests and shows (`layby`, `uturn`, `roadlights`,
  `roadset/*_show`), `moneytest` and the shots that step their saves run it, since their depots may have no homes in reach. Cuts and
  the waiver are not saved, so a joining client starts without them, and `ui_shot.sh` on a save that plays needs it in
  `UI_SHOT_START`.
  A cut driver goes when it next plans a duty, so one already set out works that duty first. `cutsite` also stops
  hiring at that base until `uncut`, so the status line turns red. `uncut` clears the unreachable marks, so the next
  link check hires. `crews` prints per vehicle its need, drivers aboard, base, relief stop, gap, `fresh`, `in depot`
  and `wait <state> <due> driver <peep>` with `, van leaves HH:MM`, `, van <id> pick up x,y [home]` or `, walks in`:
  the fields of `GetPeepCrewWait`.
- `peeps_line` edits of a timetable (`window`, `mode`, `copy`, `freq`, `hours`, `dep`, `every`) change all three plans of
  a line. With `weekdays`, `weekend` or `festival` before the action they change that plan alone.
- `peeps_plan [days] [seed]` prints the departures of each generator case of [design/line-periods.md](design/line-periods.md)
  and checks random days. It reads no game state, so it runs anywhere, the title game included.
- `peeps_line wagons <train> <wagon|last> <count>` buys wagons onto a front engine in a depot as its owner and prints
  the crew it needs, so a test grows a crew. It changes state, so it goes in `SYNC_STEPS`.
- `peeps_line headmove <line> <engine | away | sold> [sell]` takes a member train's front engine off the front in its
  depot, by a move or a direct sale (`sold`), with the line's window open on it, and prints where the record went and
  which vehicle the window `edits through`, `closed` once it turned to the timetable half. It needs a member in a depot,
  which `peeps_line buy <line>` puts there. `peeps_line list 3 rail` lists the standing
  save's train lines, all company 3's.
- `peeps_line order <vehicle> reimport` exports a vehicle's order list and imports it back with replace, as the
  orders window's Manage list does, and prints the dispatch schedules and departure records before and after. On a
  line's list both stay. It changes state, so it goes in `SYNC_STEPS`.
- Jobs recount at the link check after a change, so a `peeps_at` line that reads them right after a sale, stop or
  order edit sees the old count: read them 2 peep minutes later. Workers past a smaller count stay until the third peep
  midnight with it lower. `peeps_depots`, its `hq` and `peeps_stations` print the soonest to leave with the days to
  it, and the held jobs as `held day a/b/c night d/e/f`, today first.
- `peeps_wear money <company> <amount>` funds a company before a test builds or cuts for it (`hq build`,
  `peeps_stations cut`) on a save without the standing save's infinite money.
- Anywhere: `peeps_stations`, and its `station`, `facilities`, `served`, `loadticks`, `roster` and `win` (opens the station window on the
  side that types it, printing the staff line's centre for a hover). `staff`, `hangarvisit` and `dwell` change state or
  log only where they run, so they go in `SYNC_STEPS`. `loadamount` and `cut` (removes the workplace platform tile)
  are single player only. `dwell` logs one station at a time, from the first call.
- Anywhere: `peeps_info`, `peeps_check`, `peeps_loading`, `peeps_regions`, `peeps_roadtypes`, `peeps_laybys` and `peeps_yards` (their counts match between sides only after `1 peeps_laybys reset` or `1 peeps_yards reset` in `SYNC_STEPS`).
- Anywhere: `peeps_townnames`. `sample` draws from its own seed, never game state, so it runs in any game, even one
  made with another town name style. `towns` lists every town's name in its own style, with its site in a Bugos world,
  so a sync test logs it with `SYNC_LOG` to compare names between the sides. `hamlet` founds towns, so a sync test runs
  it on both sides through `SYNC_STEPS`, the only way to name hamlets there, since test saves hold their towns from
  growing and `TryFoundHamlet` runs only on growth.
- A setting changed from a client kicks it as a server-only command, so a sync test changes a setting through `rcon`:
  `SYNC_START="rcon_pw <pw>"` and `SYNC_STEPS='<month> rcon <pw> "setting <name> <value>"'`. The server runs its own
  `rcon` line locally.
- Single player only: `peeps_demand test`, `peeps_at`, `peeps_buywin ... depot`, `peeps_railstation`, `peeps_foundstore`, `peeps_clear`,
  `peeps_ownland`, `peeps_towngoal`, `peeps_deliver`, `peeps_stationfeed`, `peeps_indairport`, `peeps_cargoline`, `peeps_newcompany`,
  `peeps_rename`, `peeps_parkline`, `peeps_break`, `peeps_roadwaypoint`, `peeps_lights presser` and `relighter`,
  `peeps_students`, `peeps_backyards`, `peeps_zones`, `peeps_stnames`, `peeps_dock`, `peeps_districts`, and the pose commands. `peeps_backyards renew` touches only towns that may grow
  and counts the rest as held.
- Offline only: `cargodest_testnet`, `cargodest_reorder`.
- `peeps_lights frames <x> <y>`, `peeps_lights armgaps` and `peeps_lights room <x> <y>` only read, so they run on any
  side.
- `peeps_when <vehicle> [<leaving | todepot | indepot | nodepot | none> <command>]` runs a console line once the
  vehicle's wait for freight comes to that state. With the vehicle alone it prints the state and the window's reason.
- `peeps_line owner <vehicle> <act>` presses its owner's button on it, on a line or off: stop all, sell, refit,
  dispatch, replace and a train's depot moves. Its `CC_HELP` lists them.
- `peeps_later [at] <ticks> <command>` runs a line later on its own side only. `at` names a scaled tick (the
  `_scaled_tick_counter`, not the date), so a client's `on_client.scr` and a server's `game_start.scr` read both sides
  at the same tick, as after a save loads. Queued lines outlive a load: a relative line goes after it, an `at` line
  may go before.
- `peeps_quay` builds and removes quays and piers only where it runs, so a sync test runs it on both sides through
  `SYNC_STEPS`. `peeps_quay ships` only reads.
- `peeps_tugs` with no argument only lists the escorts and boats. `peeps_tugs escorts <n>` sets a test escort count per station that is not saved, so a
  sync test runs it on both sides through `SYNC_STEPS`.
- `peeps_van` (all but `list`) builds vans only where it runs, so it goes in `SYNC_STEPS`, or in `SYNC_START` before
  the client joins, which also checks the join sends the vans. `many` draws from a seed of its own, so both sides send
  the same vans. A van from a road tile belongs to the first company. `trace on` prints each halt, leave and end with
  its state tick on the side that types it, and `win` opens a van's window there, so both may run anywhere.
  `list` adds a `vanrider,<van>,<peep>` line for each peep aboard.
  `crossings look` reads only the crossings the side itself sent vans over.
- `peeps_van round` plans and books rounds, so it goes in `SYNC_STEPS` too. It takes day workers at home, not on night
  shift, nearest the place but past a 10 tile walk, so the vans have someone to fetch. Its times are the next peep clock
  minute of that time, and a finish time plans the home round for the same drivers. A trailing `walkers` takes only
  drivers with no road beside home. `rounds`, `depots`, `map` (the roads round a tile), `pickup` (where a driver living at a tile gets in) and `peep`
  only print.
  With `trace on`, `vanarrive` logs each round's arrival at its place against its target, `vanleg` each leg driven,
  `vanplanleg` each planned leg's drive at the limits, and `vannowalk` each driver who cannot walk on.
- `peeps_van hold <vehicle>` stops a van where it stands and `go` lets it drive on, to make a round late on purpose.
  `giveup` cuts its round where it stands, as a van with no road does. `hold|go|giveup base <x> <y>` acts on every van
  out of that base, and prints `no van out` when none is. All three change state, so they go in `SYNC_STEPS`. A held
  van's driving and waiting clocks stop with it.
- Drawing only, on the side that types it: `peeps_night` and `peeps_walkers`, so they go in `SYNC_CLIENT_STEPS`, never
  `SYNC_STEPS`. A headless run lists no walks. `peeps_walkers bench` prints after the console closes, so capture it
  with `script <file>`.
- `peeps_list` opens and prints the People list on the side that types it, and reads only. Each row prints with its
  point on screen, so a test clicks it with xdotool.
- `peeps_roadruns` only reads, so it runs anywhere. `census` counts town road runs, corners and staircases by town
  size and road class, and classifies each corner at a run of 2 or less. A run of diagonal pieces counts once on its own
  `diagonal:` line (runs, pieces, run lengths), never as corners or stairs, while a lone piece that draws as a stock
  corner stays a corner. `towns [count]` lists the towns with the most
  corners a tile. `buses <ticks> [interval]` arms a sampler on the side that types it, and `buses` prints it: speed
  kept and its causes, the share of all bus time in each state (driving, at a stop, in a depot and why), buses
  standing 2000 ticks or more, and the depots buses sat in for no listed reason with what stands in their exit. The
  interval stays at 4 or less, since a bus can cross a whole corner tile between samples. Its `roadruns pieces` line
  counts road vehicle parts of any kind on diagonal pieces, those outside their piece's half tile, those overtaking and
  articulated parts standing on the part ahead.
- `peeps_diagroad` `info` and `count` print anywhere. `build`, `remove`, `raise` and `lower` change the map as the
  first company (Street as a town, owned by the nearest), and `break` breaks down a vehicle, so they go in `SYNC_STEPS`.
  `nubs keep` and `nubs take` set a switch no client shares, so they run in single player only.
- `peeps_ramp` builds as the first company, with no vehicle or money in the way of the choice, then compares the trial,
  the build and the price. `bad` ends a line that failed. Its `ghost,` lines are what the player would see: the sprite
  count, the marked tiles and the label. `tools/roadset/ramp_show/run.sh <work dir> <binary>` runs every row of the
  ramp tool's page ([ui/ramp-tool.md](ui/ramp-tool.md)) through it.
- `peeps_motorway try` but `clear` builds with `DoCommandFlag::Auto`, so it refuses to clear what stands in the way, as a
  drag does. `try roadbridgeforce` drops it, so a road bridge head can replace a road tile with a road running on under
  its first span, the case `AddJunctionsLeadingTo` follows under a head for. Both take a bridge type (0 to 12) after the
  end tile and build the plain bridge without one. Every `peeps_motorway` subcommand that changes the map floods its
  walk marks at once, so a `peeps_walkzone` on the next line of a month script reads the change.
