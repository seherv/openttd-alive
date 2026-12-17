# Air traffic control

Opened in the airport tool discuss (docs/ui/airport-tool.md) on 2026-11-16. The user wants runways that work both ways
like real ones, and asked for basic air traffic control to share them. Built with modular airports
(custom-airports.md), after the prototype.

## Decided (user, 2026-11-16)

- Runways work like real ones. Either end lands and takes off, there is no landing-only or take-off-only end.
- Planes reserve their way on the ground (an idea kept from J0anJosep's branch). The user counts it as part of the air
  traffic control.

## Decided from Claude's defaults (user, 2026-11-16)

- Ground: a plane moves only once it holds the whole way to its next stop (a stand, a hold line, the hangar), like a
  train behind path signals, so planes wait and never jam nose to nose. A plane crossing a runway on the ground needs
  the runway like any other user.
- Runway: one plane holds a runway at a time, from its final approach or its line-up until it turns off or has flown
  past the far end. When planes wait to land and to take off, they take turns. With two or more runways, each plane
  takes the one nearest its stand.
- Air: an arriving plane gets a stand and a runway turn before it starts its approach, else it circles, as planes
  already do in the base game.
- Direction: a runway works one way at a time, into the wind. A map-wide wind turns every few days, drawn from the
  game's random and saved, and a windsock at each airport shows it. An airport turns its runways round only once they
  are clear. A runway whose other end no taxiway reaches keeps the direction that works, whatever the wind, so an
  airport never locks up.
- Load shows on the map: planes circling and queuing at hold lines. That queue is the sign to build a second runway.
- Runway slots (custom-airports.md Ideas raised): drop. Slots ration how many lines may use a runway, booked ahead.
  The controller above only decides who goes next and caps nothing. Slots would earn a place only if timetabled lines
  keep running late from runway queues, which play will show.

## Built (step 3 of modular-airports-build.md, 2026-11-17)

How the code does it is in docs/airports-atc.md. What a player sees, and each default Claude picked:

- Turns: after a takeoff or a crossing, a plane circling that could land goes next, and after a landing a plane on
  the ground goes next. Circling planes land in the order they left their last stop, and the next one cuts straight
  back to the gate once the runway is free, so a runway stands empty only for that short flight.
- Nearest runway: a plane leaves from the runway nearest its stand by taxiway, and lands on the one with the shortest
  way to a stand that is free right now.
- Wind: starts from the south-west, turns one or two compass points either way every 1 to 4 clock days. A wind
  straight across a runway counts as one point further clockwise.
- A direction belongs to one landing or takeoff. A plane already cleared finishes its way, and the next plane uses
  the new direction, so a runway turns round only when it is clear.
- One-way runways: a runway joined to taxiways at one end only is left by taking off away from that end and landed on
  towards it, whatever the wind. One joined only in its middle is used by taxiing back along it. So an airport with a
  joined runway never locks up.
- Runway needed, by class and top speed since no NewGRF property carries it: small planes 4 tiles under 600 km/h and
  7 from there, large planes 9 tiles under 950 km/h and 10 from there. The buy window shows it, orders to an airport
  with no runway long enough are refused, and the yearly order check reports one that became too short. A hangar
  takes only planes its own runway is long enough for: they are not sent there for service or built there.
- Rolls: a takeoff lifts off about one tile short of the plane's need, a landing brakes over the run to its exit.
- A landing can go wrong only in the first 4 tiles of its roll (crashes are off by default since 2026-11-17).
- A taxiway may cross a runway, straight over. The crossing plane waits in front of it for its turn.
- Runways still cannot cross each other. A runway tile holds one axis and belongs to one runway everywhere in the
  code, and step 7 (diagonals) reworks runway tiles anyway.
- Not built here: the windsock and every marking (step 4).
