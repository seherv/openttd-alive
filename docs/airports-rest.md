# Airports: noise, remote stands, toolbar

Step 6 of [design/modular-airports-build.md](design/modular-airports-build.md) in `jgrpp/src/`: the noise dent on
town ratings, slower boarding at remote stands, and the classic airport button gone from the toolbar. Saves nothing.
Read this before changing the approach strip, the monthly rating aim, a stand's load speed or the airport toolbar's
buttons and hotkeys. The fuel farm's tank is company fuel's (docs/peeps-fuel.md).

## Noise dent

- A house under an approach strip of a modular airport costs the airport's owner `NOISE_RATING_PER_HOME` (10)
  rating points with that home's town, capped at `NOISE_RATING_CAP` (100, half a band) per town and company
  (`airport_modular.cpp`). A house of several tiles counts once, by its north tile. The cap bounds the dent where the
  company has a station near the town; with none, noise sets an absolute ceiling instead (below).
- The strip is `ForEachApproachStripTile` in `airport_modular.h`: `MODULAR_APPROACH_STRIP_LENGTH` (3) tiles past each
  runway end, `MODULAR_APPROACH_STRIP_HALF_WIDTH` (1) tiles each side of the centreline, off-map and void tiles skipped.
  The runway drag's tint in [airports-look.md](airports-look.md) calls it at the ends of the runway the drag makes, run
  on over the joined airport's runway tiles along the same axis, so it tints the strips the game will count.
- Only a runway planes can land on counts (`IsModularRunwayLandable`, in `aircraft_modular.cpp`), and both its ends
  count, since planes land into the wind either way. The taxi search runs only for a runway that has homes in its
  strips.
- A home counts once per company, even under two strips or two airports of that company. `AddTownAirportNoise` fills
  `TownStationCompanies::noise` and `heard` for every company in one pass over the stations, so the monthly step costs
  one station pass per town. Each airport's line (`GetTownAirportNoise`) counts its own homes, so two lines can name
  the same home.
- An airport of no company is never heard (`IsHeardAirport`): a company that goes under is heard through the
  months its sale is offered, until its stations pass to no owner. A closed airport is still
  heard, since its planes still take off.
- The dent goes into `PeepRatingAim` (`peeps/peep_mood.cpp`). With a station near the town, as before: the active aim
  (`RATING_INITIAL` plus halves) and the idle aim (`RATING_MEDIOCRE`) both drop by the points. With no station near,
  the aim is `min(max(rating + debt, RATING_MEDIOCRE), RATING_INITIAL - points)`: noise from afar lowers a rating
  above the start less the points to that, never lifts a lower one, and holds once there. So one home under a far
  strip brings an Outstanding rating down to 490, the start less the 10 points, not 10 below where it stood. A dent
  from the current rating would need the rating before the noise saved, since it repeats each month otherwise. The
  monthly step moves the rating toward the aim `RATING_MONTHLY_STEP` (40) at a time, so the dent shows over a few
  months. Once the runway goes it fades where the company has a station near, and stays where it has none, as any
  rating there stays. The vanilla rating path has no dent.
- `GetTownStationCompanies` (`town_cmd.cpp`) sets `present` and `active` from stations near the town only. Its
  `heard` mask holds each company with an airport heard over the town's homes, wherever it stands, and
  `UpdateTownRating` makes the town rate that company at once.
- Station index order and sorted tiles keep both sides of a network game on the same count. Nothing is cached, so
  removing a runway mid-month takes effect at the next monthly step.
- The council window's rating rows (`peeps/peep_council_gui.cpp`) draw one silver line per heard airport under the
  company's row: "Aircraft noise over N homes from <station>" (`STR_LOCAL_AUTHORITY_AIRPORT_NOISE`). The line runs
  under the figure columns up to Earned, and the window measures it when it opens, as the rating rows, with room for a
  two-digit home count. A company heard
  with no station near gets its band and the band it heads for, without figures.

## Remote stands

- A stand whose nose touches no terminal is remote (`IsRemoteStand` in `airport_modular.cpp`). A stand touching a
  terminal only at a corner is remote. A remote stand draws without a jet bridge.
- `RemoteStandLoadTicks` (`aircraft_modular.cpp`) multiplies a plane's loading slice by
  `REMOTE_STAND_LOAD_TICKS_FACTOR` (2) at a remote stand, called after `PeepStaffedLoadTicks` in `LoadUnloadVehicle`
  (`economy.cpp`). It covers all cargo. The remote check reads the map each slice, so a terminal removed under a
  loading plane slows its next slice.
- The stand tooltip names the half speed. The apron bus picture is step 5's.

## Toolbar

- The classic airport button and its picker window are gone, with `CcBuildAirport`, `PlaceAirport`,
  `InitializeAirportGui`, `GetCustomAirportSprite` and `GetAirportTextCallback`. Helicopter stations went with the
  picker: `aircraftset/` sells 6 planes, none a helicopter, and hides the base game's aircraft 0 to 40.
- Hotkeys: 1 runway, 2 taxiway, 3 terminal, 4 stand, 5 hangar, 6 fuel farm, 7 demolish, R remove, F flip, in the
  `hotkeys.cfg` group `modular_airtoolbar`. The classic toolbar's `airtoolbar` group put demolish on 2, so a config
  that kept it no longer moves the taxiway key.
- The six piece buttons are image buttons showing `SPR_AIRPORT_ICON_*` (`table/sprites.h`), the last 6 sprites of
  `airport_art.grf` ([sets-airport-icons.md](sets-airport-icons.md) Toolbar icons). Each tooltip names the piece and its key.
- With the picker went its strings, `STR_ERROR_CAN_T_BUILD_AIRPORT_HERE` and the toolbar's `OnInvalidateData`, which
  the engine code called when a plane went on sale.
- Classic airports, `CmdBuildAirport` and existing classic airports still work: `peeps_airport <company> classic`
  and `peeps_paxline` build them.

## Testing

- `peeps_airport noise` prints each town's homes per airport and each owner's points, rating and whether the town
  rates it. `peeps_airport tile` names a stand's boarding (`bridge` or `remote`) and a home's town, a road or water.
  `peeps_airport planes stand` lists only planes at a stand, with `load ticks` left in the slice.
- `tools/planes/run.sh <work dir> [months]` is the airport game test, and `tools/planes/check.py` judges it. It plays
  the flat 256 scene map at day length 16 for 6 months headless with our sets, drivers waived and random crashes off.
  `peeps_paxline` builds two small airports 80 tiles apart and 5 planes, and station 0's straight runway is swapped
  for an 8 piece diagonal one. Month 2 sends a taxiing plane to its hangar, month 3 turns the wind from SW to NE,
  month 4 tries to remove the diagonal runway under a plane rolling out, and month 5 crashes a plane on its rollout.
- It fails on landings that do not rise by 2 a month for each plane, a plane not running, a hold check with stale,
  missing or shared pieces in any log, a runway roll the turn does not move, a plane aiming at station 1 against its
  roll, a hangar visit that never comes, a removal that is not refused, a crashed plane that stays, and an end save
  that loads to other holds or another plane count. A run takes about 2 seconds, plus the set copy, and
  `tools/regress.sh` runs it as its `planes` line.
- On `standing.sav` an airport with a runway down x 424 from y 520 to 531 by town 18 covers 5 homes in its south
  strip (50 points). Measured 2026-11-17: the longest slice at its remote stands averaged 54 ticks, 27 at its bridged
  ones, and a stand visit 80 against 52 ticks.
