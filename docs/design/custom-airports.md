# Custom airports

Checkpoint of the 2026-10-29 discuss. Opened by the user: build our own airports, like roads and rails, and maybe
air routes. Air routes were dropped by the user in the same message.

## What the engine does

- An airport is one fixed layout with a hard-coded state machine (`AirportFTAClass`, `airport.cpp`). A plane on the
  ground steps through numbered positions in `aircraft_cmd.cpp` (`AirportMove`, `AirportFindFreeTerminal`), it
  never pathfinds. So airport tiles are not road tiles.
- A NewGRF airport (Action 0 feature 0D, NML `FEAT_AIRPORTS`) gives a new footprint and art but must borrow one of
  the 8 built-in state machines, and its functional tiles sit where that machine expects them. Gate and runway
  counts come with the machine.
- A station outlives its last facility for 8 days (`Station::delete_ctr`), so demolish and rebuild a bigger airport
  joining the same station keeps the name and the waiting cargo. Planes already circle when the runway or every gate
  is busy.

## Attack

- Planes are a thin mode here: 48 seats at the smallest, 150 tiles of range, continental Europe where domestic
  flying is a niche. New airport shapes change looks and fit, not play.
- Finding a way along taxiways is bus-easy (user, 2026-10-29, agreed). The cost is elsewhere. Planes neither pass
  nor reverse, so taxiways need train-style path reservation or two planes meet nose to nose and jam for good. One
  plane holds a runway at a time and lines up with its heading. Every place that reads the fixed state machine
  changes: saves, NewGRF airports, script API, helicopters, oil rigs.
- Airports already drive sprawl (docs/design/town-sprawl.md: satellites and hamlets start at far airports), so
  where an airport goes is already the land-use decision that matters in the people sim.

## Directions

- A, airport set. An `airportset/` beside roadset: European regional and city footprints and art over the
  vanilla machines, with rotations. Days of NML and Gemini art. Gates stay per class.
- B, growing airport. One airfield that expands in place as passengers through it grow, airstrip to regional to
  city to hub, the way houses grow. An expand command that rebuilds the next class on the same station, the land
  reserved through a council land deal (docs/design/local-authority.md), the noise limit as the politics. Small
  engine work on top of what exists.
- C, modular airports. Runway, taxiway, apron, terminal and hangar tiles with a new ground controller. Not before 2027.

Decided (user, 2026-10-29): C, modular airports, well after the prototype. A and B are dropped. Moved up (user,
2026-11-16): the build starts now, plan in modular-airports-build.md. The ideas below
wait for C, since they belong to the same airport window and ground controller.

## Why C (user)

- Placement: an airport takes the shape of the land, not a perfect rectangle.
- Runway length per plane: a short strip for small planes on a space-limited island. Simutrans-Extended does this,
  each plane has a minimum runway length and cannot use a shorter one. Simutrans-Standard lets any plane use any
  runway.

## Plane movement

- The user dislikes planes reaching speed almost at once (2026-10-29) and wants their movement fixed with C.
- Cause: every plane in our set has acceleration 27 (aircraftset), which `UpdateAircraftSpeed` turns into about 16
  km/h a tick. An A320 reaches 896 km/h in about 55 ticks, 1.5 s at normal speed, the ATR 42 in under 1 s. Vanilla
  planes use 18 to 50, so the base game does the same.
- With C: a takeoff roll that builds speed along the runway and lifts off at a rotation speed, a slower gain in the
  climb, a slowdown on the approach and a braking roll after touchdown. The runway length a plane needs falls out
  of its roll, which ties this to runway length per plane.
- Any time before C: the acceleration property alone, one number per plane in `aircraftset/tools/aircraft.py`. At 1
  an A320 takes about 40 s to cruise. Lift-off stays at a fixed point on the runway, so a slow plane leaves the
  ground slow. Open in the plane stats discuss.

## Own build

- Decided (user, 2026-11-14): no port of J0anJosep's `MultitileAirports` branch (github.com/J0anJosep/OpenTTD, 143
  commits on 2024 vanilla). The user dislikes its look and distrusts its code, so we write the art and the logic.
  Ideas kept from it: only terminal tiles carry catchment, and path reservation on the ground. Runway ends that only
  land or only take off, and ready layouts as stamps, were dropped (user, 2026-11-16).
- Runway length in tiles, at the speed scale's 310 m a tile (vehicle-set-train-ship-aircraft-builds.md), from real
  takeoff runs: ATR 42 4, Embraer 190 and A320 7, A330 9, 747 10. The base game's runways come close: small airport
  4, commuter 5, city 6, international 7, intercontinental 9. Open in docs/ui/airport-tool.md.
- The build tool is docs/ui/airport-tool.md.

## Ideas raised

- Runway slots instead of air routes: a runway takes so many movements an hour, line departures take slots once
  timetables arrive, the airport window shows the slot sheet. Proposed dropped in docs/design/air-traffic-control.md.
- The airport as a hub: a rail or bus station joined to the airport station, so peeps arrive by land.
- A cargo apron for the ATR 42-300F and the 747-400 BCF.
- Airport jobs are decided (features.html infra-jobs, later).
