# Air traffic control at modular airports

How planes share runways at a modular airport: the wind, the runway a plane picks, the turns planes take, taxiways
across a runway and the runway a plane needs. Step 3 of
[design/modular-airports-build.md](design/modular-airports-build.md), decided in
[design/air-traffic-control.md](design/air-traffic-control.md). The mover itself is in
[airports-planes.md](airports-planes.md). Read this before changing a runway pick, the wind, the turn rule, a runway
crossing or `GetAircraftRunwayNeed`.

## Wind

- `_airport_wind` (`airport_modular.h`) is one wind for the whole map: `from`, the compass direction it blows from, and
  `ticks_left` until it turns. `ResetAirportWind` starts a game at SW with a turn due on the first tick.
- `RunAirportWind` counts down each game tick, from the game loop beside `OnTick_Peeps`, since `OnTick_Station` runs
  only once every day length factor ticks. At 0 it draws from `_random`: one or two compass points, either way, and 1
  to 4 clock days (`PEEP_TICKS_PER_DAY`) until the next turn.
- `GetRunwayWindRoll(axis)` is the way a plane rolls on that axis, into the wind. A wind straight across counts as
  one compass point further clockwise, so every runway always has a wind side.
- A direction belongs to one landing or one takeoff, never to the runway. A plane's roll is fixed when it gets the
  runway, and it holds the whole runway until it is off. So a runway turns round only between two planes, when it is
  clear, and no map bit stores a direction.
- When the turn changes the roll on either axis, `SetAirportWind` calls `OnAirportWindTurned`: every plane in its
  holding loop picks its runway end again and starts its loop afresh when the end changed. A plane still inbound picks
  at the entry leg, and one on approach, rolling or lined up finishes the way it was cleared.
- Saved in the `AWND` chunk (`sl/peep_wind_sl.cpp`), 5 bytes: the direction and the countdown.

## Runway needed

- `GetAircraftRunwayNeed(engine)`: no NewGRF property carries a runway length, so it follows the plane's class and
  top speed as the buy window shows it (`GetDisplayMaxSpeed`, with the NewGRF speed callback). A small plane needs 4 tiles under 600 km/h and 7 from there. A large plane (`AIR_FAST`) needs 9 tiles under
  950 km/h and 10 from there. That gives the ATR 42 4, the Embraer 190 and A320 7, the A330 9 and the 747 10.
- `ModularAirportPieces::longest_runway` is the longest runway joined to a stand over taxiways
  (`ModularAirportLongestRunway`), and `usable` means it is at least `MODULAR_RUNWAY_MIN_LENGTH` (4).
  `hangar_runway` is the longest joined to a hangar, kept only on a usable airport, and `HasHangar` means it is not 0.
- `CanAircraftUseHangar` also needs `hangar_runway` to reach the plane's need: depot orders, servicing and the
  nearest hangar search. Building a plane checks the hangar itself (`CanLeaveModularHangar`, a taxiway from its door
  to a runway long enough), since one airport can hold separate taxiway networks: `CmdBuildAircraft` gives
  `STR_ERROR_AIRPORT_RUNWAY_TOO_SHORT`, and the buy list, clone, autoreplace and a line's buy fix
  (`LineDepotNear`) follow it. So a plane is never built in a hangar it cannot fly out of.
- Replace fleet skips a model too long for a stop's runway (`LineMisfit::Runway`, `STR_ERROR_LINE_RUNWAY`).
- `CanVehicleUseStation` refuses a modular airport whose `longest_runway` is under the plane's need.
  `GetVehicleCannotUseStationReason` then gives `STR_ERROR_AIRPORT_RUNWAY_TOO_SHORT`, and the yearly order check sends
  the news `STR_NEWS_PLANE_USES_TOO_SHORT_RUNWAY` (`IsModularRunwayTooShort`).
- The buy window prints the need (`STR_PURCHASE_INFO_AIRCRAFT_RUNWAY`).
- Every pick skips a runway shorter than the need. A plane in the air whose airport lost its last long enough runway
  aims at nothing (`mod_threshold` is `INVALID_TILE`) and circles over the airport until one is back.
- Takeoff: the plane rolls from taxi speed and lifts off `(need - 1) * 16 - 8` pixels on. Landing: it brakes from
  approach speed to taxi speed over the straight run to the tile it turns off or turns round at. Both follow
  `RollSpeedLimit`, a square root curve, which is a steady pull or brake.
- A landing can go wrong (`MaybeCrashAirplane`) only in the first `CRASH_CHECK_TILES` (4 tiles, 6 pieces on a diagonal runway) of the roll, while the
  plane is faster than taxi speed.

## Takeoff pick

- `PickTakeoffEntry` tries three ways onto a runway, in `TakeoffEntry` order, each by the shortest taxi path whatever
  is held: `IntoWind` (a taxiway tile that leaves the need ahead into the wind), `Downwind` (one that leaves it ahead
  the other way), `Backtaxi` (any tile beside a runway long enough, then back along the runway until the need lies
  ahead into the wind).
- So a plane takes off from the runway nearest its stand by taxi path, into the wind when the taxiways allow. A runway
  one end of which no taxiway reaches works one way whatever the wind, and one joined only in its middle is used by
  taxiing back along it.
- The plane then holds a free path to the nearest free tile of that kind (`TaxiGoal::HoldShort`, `PlanTakeoff`) and
  waits there. `TryTakeRunway` gives it the whole runway and a path along the runway tiles to where its roll starts.
- A plane holding short plans again at every retry, so a wind turn sends it to another tile or lets it roll the other
  way.

## Landing pick

- `PlanLanding(runway)` tries, whatever is held: into the wind with a taxiway to turn off at once the plane has
  slowed (roll index `need - 1` or later), the other way with one, then into the wind and back along the runway to a
  taxiway it passed (`FindLandingRoute` with `backtaxi`, runway tiles twice in `mod_path`).
- `PickLandingThreshold` takes, of the runways long enough: one with a free way to a free stand before one without,
  then the one the plane already aims for, then the shortest way from threshold to stand. So a plane lands on the
  runway nearest a free stand it can reach. A plane bound for a hangar picks by the way to a hangar first.
- It runs when the aimed end stops being valid, once a loop on the entry leg, and on a wind turn. A plane that just
  arrived on its entry leg (from `LEG_INBOUND`) keeps its end while any way, free or held, leads off it (`keep_aim`),
  so two runways whose ways are held in turn cannot send it back and forth for ever.
- `FindClearedLanding` is the way a plane would hold right now: the kind of way the taxiways allow (straight off, else
  back along the runway), free of holds. `TryLandingClearance` at the gate needs it and a free runway.

## Turns

- `m8` bit 7 on a runway tile (`HasRunwayLandedLast`, set on every tile of the runway by `HoldRunway`) says whether
  the last plane given the runway landed. A takeoff and a crossing clear it.
- `LanderHasTurn(runway)`: the last grant went to the ground, and a plane in its holding loop (any leg but
  `LEG_INBOUND`) aims for this runway and could land right now. Then `TryTakeRunway` and `TryCrossRunway` leave the
  free runway alone, so the plane lands when it next reaches the gate.
- After a landing the bit is set, so the next plane on the ground goes first: `GroundHasTurn` makes `TryLandingClearance`
  refuse while a plane holds short of the runway or stands in front of it to cross (`FindRunwayWait`). That plane asks
  every `GROUND_RETRY_TICKS`, so the plane in the air loses one loop at most.
- `FindRunwayWait` skips a stopped plane and one `IsKeptOnGround` (out of range of its next stop, or on a conditional
  order), which `DecideOnGround` leaves where it is, so neither holds the turn for ever. It finds the runway a plane
  holding short takes the way its next retry does (`PlanHoldShortTakeoff`).
- A plane holding a runway (`mod_runway`) cannot be stopped (`STR_ERROR_AIRCRAFT_IS_ON_RUNWAY`), or it would block it.
  A plane already stopped there can still be started.
- The whole loop counts, not only its last legs. With a narrower rule a takeoff granted while the plane is far round
  can still hold the runway when it reaches the gate, round after round.
- Landers go in order of `current_order_time`, the time since their last stop, lower index first on a tie:
  `HasOlderLander` makes `TryLandingClearance` refuse while an older plane for the same runway could land now. Without
  it a plane whose loop kept it reaching the gate while the runway was held never landed (4 of 10 in the turns test).
- `ShouldCutToGate`: the next lander, on the side or back leg of its loop, turns straight for the gate once the runway
  is free and the air has the turn, so the runway does not stand empty while it flies the rest of the loop (48 tiles,
  about 800 ticks). It looks every 16 ticks (`tick_counter`), since each look searches the ways to the stands.
- Both go through `FindTurnLanding`, which searches the plane's own way first, since the turn checks search every
  other looping plane's.
- A plane that cannot land now (no free stand, a closed airport) has no turn, so ground planes keep leaving and free
  the stands.

## Crossings

- `FindTaxiPath` steps over taxiway tiles. A runway tile beside a taxiway tile is stepped over to the taxiway tile
  straight opposite, one step of two tiles, and the runway tile goes into the path between them. A way never runs
  along a runway and never crosses two runways side by side in one go.
- Runway tiles in a path carry no hold of their own (`IsHeldByPath`). A runway is held only as a whole, through
  `mod_runway`.
- A taxiing plane whose next tile is a runway stops in front of it (`TryCrossRunway`) and needs the runway free and
  its turn, like a takeoff. It lets the runway go at the middle of the taxiway tile beyond (`LeavePathTile`).
- It waits holding the rest of its way beyond the runway. Every plane on a runway already holds its own way off it, so
  the wait always ends.
- `IsAirportPieceInUse` scans the planes' paths for a runway tile, so a runway tile in a waiting plane's way cannot
  go though no hold bit is set on it.

## Runway crossings

- A straight runway dragged over one of the other axis sets m8 bit 11 on the shared tile (`IsRunwayCrossing`). Its
  direction bits keep one axis, and `GetRunwayPieceTracks` gives both tracks, so the cached list holds both runways.
- Only through the middle of both: each runway must go on past both sides
  (`CheckRunwayCrossings`, `STR_ERROR_AIRPORT_RUNWAYS_CROSS_END`). So a crossing is never a landing threshold, an
  end, a taxi entry or a taxi crossing. A crossing one tile in from an end takes that end's touchdown bars. A diagonal
  runway never crosses.
- A plane holds its runway through `mod_runway` as before. The shared tile's hold bit makes the other runway busy
  too (`IsRunwayFree`), so one plane uses the pair at a time. `RunwayAt` takes the plane's roll to pick which runway
  of a crossing a threshold names, since a take-off may start on one.
- Runways joined by crossings take turns as one (`RunwayTurnGroup`): `HoldRunway` sets the landed-last bit on all of
  them, and the turn checks count planes waiting for any of them. Per runway turns let landers on one starve the
  ground planes of the other. The group's first runway in the airport's list holds the bit that counts, since a new
  runway piece starts with its own, and two checks reading different bits each yielded to the other for ever. Two
  parallel runways crossing a third take turns too, though they share no tile: simpler, and it costs only
  throughput.
- Remove: a drag one tile wide along a runway takes only that runway off a crossing (`ClearRunwayCrossingPart`),
  refused with aircraft in the way while a plane holds that runway (`IsRunwayAxisHeld`). A single tile, an area or
  the bulldozer clears both. `SettleRunwayCrossings` turns a crossing left at a runway's end into a plain piece of
  the other runway.
- Look: both centrelines and no edges, numbers or lights on the shared tile. The windsock skips it.
- `peeps_airport holds` also counts `shared`, tiles two planes' paths or runways cover, which must stay 0.

## Test command

- `peeps_airport wind` prints `wind,from <dir>,turns in <ticks>` and one line per runway: `runway,<station>,
  <length><axis>@<x>_<y>,roll <side>,last <landing|ground>,held <0|1>,landers N,takeoffs N,crossers N`
  (`GetModularRunwayStatus`). `landers` are planes in their loop, `takeoffs` planes holding short.
- `peeps_airport wind <n|ne|e|se|s|sw|w|nw> [ticks]` sets the wind and the time to its next turn, only where it runs.
- Each `plane,` line of `peeps_airport planes` ends with `need <tiles>` and `aim <x>_<y> <side>` or `aim none`.
