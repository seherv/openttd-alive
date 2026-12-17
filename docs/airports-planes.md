# Planes at modular airports

How a plane lands at, taxis on and leaves a modular airport: the mover in `jgrpp/src/aircraft_modular.cpp`. Step 2 of
[design/modular-airports-build.md](design/modular-airports-build.md). The pieces and their map bits are in
[airports-code.md](airports-code.md), and how planes share runways (wind, runway picks, turns, crossings, runway
lengths) in [airports-atc.md](airports-atc.md). Read this before changing the mover, a tile hold, a piece removal
check or the aircraft save fields.

## Entry

- `AirportGoToNextPosition` calls `ModularAircraftMove(v)` first. It returns false for a plane it does not own, and
  the classic state machine then runs.
- The mover takes a plane (`AIR_AIRCRAFT`, never a helicopter) whose `targetairport` is modular and that flies
  (`state == FLYING`) or sits hidden on a hangar piece. From then on `Aircraft::mod_phase` is not `None`.
- `CanVehicleUseStation` takes a modular airport only for a runway plane, only while `ModularAirportPieces::usable`
  is set (a runway of `MODULAR_RUNWAY_MIN_LENGTH` (4) tiles or more joined to a stand over taxiways) and only when a
  joined runway is long enough for the plane (airports-atc.md Runway needed). `FindNearestHangar` skips an airport
  that is not usable.
- The hangar accessors (`IsHangar`, `GetHangarTile`, `GetHangarExitDirection`, `GetHangarNum`, `GetNumHangars`) answer
  from `modular.hangars`, every hangar piece. `CmdBuildAircraft` puts a new plane at the hangar tile's centre.
- `Airport::HasHangar` answers from `modular.hangar_runway`: the airport is usable and a landing plane can reach a
  hangar's door over taxiways. Depot orders, servicing and breakdowns ask it through `CanAircraftUseHangar`, which
  also wants that runway long enough for the plane (airports-atc.md Runway needed), so a hangar no taxiway joins is a
  building a plane can be sold in and nothing more. When a build or a removal turns it off,
  `RefreshModularAirportPieces` drops every depot order to the station.

## Phases

- `enum class ModularPhase` in `aircraft.h`: `Hangar`, `Taxi`, `Pushback`, `Stand`, `Roll`, `Climb`, `Fly`,
  `Approach`, `Rollout`. One `Move<Phase>` function each, `MoveTakeoff` for Roll and Climb.
- `SetState` mirrors the phase into the classic `state` (`TERM1`, `HANGAR`, `TAKEOFF`, `STARTTAKEOFF`, `ENDTAKEOFF`,
  `FLYING`, `LANDING`, `ENDLANDING`), so the order code, the windows and `MapAircraftMovementState` read a modular
  plane as a classic one. An order change in flight goes through the classic `AircraftNextAirportPos_and_Order`,
  and `MoveFly` picks its threshold again when `IsThresholdValid` fails.
- At a stand the plane loads through `AircraftEntersTerminal` as at a classic terminal. `DecideOnGround` then sends it
  to a hangar (a depot order for this airport, or no order left) or towards a runway, as `ReadGroundOrder` reads the
  order. `FindRunwayWait` reads it the same way.
- A stand is entered nose first from the taxiway tile behind it, a hangar through its door. Leaving a stand is the
  `Pushback` phase: the plane backs onto that taxiway tile at half taxi speed, then taxis.
- A taxiing plane rolls through each tile's middle (`AirportPieceCentre`), but where its path turns 90° on a taxiway
  tile whose paint draws one curve between those edges (`IsTaxiwayTurn`), it crosses on the diagonal from the middle
  of its entry edge to the middle of its exit edge, turning 45° at each (`PathWaypoint`). Two such corners in a row
  make one diagonal. A path's first and last tile, a tile beside a runway on the path and a pushback keep the middle,
  so stands, hangar doors, hold-short tiles and runway exits line up and let go as before. A plane saved by an older
  build past a corner's entry edge rolls on to the middle, then follows its path.
- In the air a plane flies a holding loop in front of its threshold (`mod_leg`, sized by `CIRCUIT_ENTRY_TILES`,
  `CIRCUIT_GATE_TILES` and `CIRCUIT_WIDTH_TILES`). At the gate leg `TryLandingClearance` lets it land when the runway
  is free, it is the plane's turn (airports-atc.md Turns) and a free way leads to a stand, or to a hangar when its
  order is a depot order or it needs servicing.
  It refuses at a closed airport and at one whose owner stopped sharing, as the classic flying handler does.
- A plane out of range of its next stop (`VehicleAirFlag::DestinationTooFar`) still reaches the mover, which lets it
  finish its way. Then it stays in its hangar or at its stand, and one on a taxiway taxis to a stand, so it never
  holds a hold line other planes need. `EnterStand` skips the stop there when its order names another station. The classic freeze would leave it holding its whole way.
- `Aircraft::Tick` runs the mover twice with the same `tick_counter`. `IsRetryStep` lets a waiting plane search again
  only on the first run, so no search runs twice in a tick.

## Holds

- `m8` bit 6 on a piece is a plane's hold (`HasAirportPieceReservation`, `SetAirportPieceReservation`). A plane holds
  its whole way before it moves: `mod_path` (the tiles ahead, the one under it first) and `mod_runway` (a whole runway,
  for a landing, a takeoff or a crossing). `LeavePathTile` lets each tile go as the plane rolls off it.
- A hangar is never held, and a runway tile only through `mod_runway`, never as a tile of a path (`IsHeldByPath`).
  A plane waits only in a hangar, at a stand, on the taxiway tile beside a runway it takes off from or crosses, or in
  the air, so two planes never meet nose to nose on a taxiway.
- `FindTaxiPath` is a breadth first search over the station's taxiway tiles. Its goals are `TaxiGoal::Stand`, `Hangar`
  and `HoldShort` (a taxiway tile beside a runway the plane can take off from). `FindLandingRoute` adds the runway
  tiles from the threshold to an exit. Which runway, which way and how a path crosses one are in airports-atc.md.
- A plane with no free way looks again every `GROUND_RETRY_TICKS` (8) ticks.
- A climbing plane lets its runway go `CLIMB_OUT_PIXELS` past the runway's end.
- A plane with a depot order for this airport whose taxiways reach no hangar keeps the order and takes off when
  another runway's taxiways do. It then lands on that runway.

## Removal, crash and sale

- `IsAirportPieceInUse(tile)`: the hold bit, or for a hangar or a runway tile a plane on it or with it in its path. A
  removal of such a piece fails with `STR_ERROR_AIRCRAFT_IN_THE_WAY`, as does a runway dragged over a held taxiway.
- Removing a hangar closes its depot window.
- `Aircraft::Crash` calls `ModularAircraftCrashed`, which keeps only the tiles the wreck lies on, the whole runway
  when it is on one, until the wreck is deleted. `Vehicle::PreDestructor` calls `ReleaseModularAircraftHold`.
  A wreck in the air holds nothing and takes the state `FLYING`, which `UpdateAirplanesOnNewStation` asserts for
  every plane bound for a station that gets a new airport.
- A plane on the ground of a station that stops being modular goes back in the air (`LeaveVanishedAirport`).

## Save

- Seven `Aircraft` fields are saved in `sl/vehicle_sl.cpp`: `mod_phase`, `mod_leg`, `mod_dir`,
  `mod_threshold`, `mod_path`, `mod_runway` and `mod_landings` (a landing count the test prints read).
- The hold bits are in the map, yet `AfterLoadModularAircraftHolds` (from `AfterLoadModularAirports`) clears them all
  and sets them again from the saved paths, in aircraft index order.
- `CheckModularAircraftHolds(st)` counts held pieces, held pieces no plane accounts for and pieces a plane's path
  covers without the bit. `peeps_airport holds` prints it, and every test expects the last two at 0.

## Test command

`peeps_airport` gains, beside the piece actions:

- `<company> fly <hangar x> <hangar y> <count> <station a> <station b> [engine]`: builds planes with orders between two
  airports and starts them.
- `<company> depot | sell | startstop <vehicle | phase>`, `crash <vehicle | phase>`, `break <vehicle | phase>
  speed | depot | landing`, `bankrupt <company>`: a phase name picks the first plane in that phase.
- `<company> close <station>`: closes the airport to landings or opens it again.
- `planes` and `holds`: one line per plane (phase, leg, state, tile, order, path, runway) and per airport the
  `usable` flag, the `hangar` runway length and the hold check.
- `when <phase> <path tiles> "<commands>" [ticks]` and `after <ticks> "<commands>"`: run console lines when a plane
  first reaches a phase, or after a delay. Single player only.
