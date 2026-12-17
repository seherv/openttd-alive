# Modular airports: build plan

Started 2026-11-16 (user: "start", ahead of the rest of the queue, since the prototype queue is down to polish).
The design is docs/ui/airport-tool.md, docs/design/air-traffic-control.md and docs/design/custom-airports.md. Code
lives in the jgrpp worktree `jgrpp-airports`, branch `airports`, off `peeps`.

## Architecture

- Coexist, never convert. The base game's airports and their state machines stay untouched, since test saves hold
  them. A station has a classic airport or a modular one, never both.
- Tiles: a piece is a station tile of type Airport, so every `IsAirportTile` reader keeps working. `m8` is unused on
  airport tiles and holds the piece: a modular bit, the kind (runway, taxiway, terminal, stand, hangar, fuel farm), a
  direction (runway axis, stand nose, hangar door, terminal's stand side) and a reservation bit. Step 1 fixes the
  exact bits and records them in the worktree's `docs/landscape.html`.
- Station: `Airport::type` gets a built-in `AT_MODULAR` spec with a dummy state machine, so `GetSpec` and `GetFTA`
  stay valid everywhere. The airport's `TileArea` is the bounding box of its pieces, so a loop over it checks
  `TileBelongsToAirport`.
- Derived, never saved: runways (a straight run of runway tiles on one axis), the taxi graph (4-neighbour joins among
  taxiway, stand, hangar door and runway tiles), stand and hangar lists. Cached on the `Airport`, rebuilt when a piece
  changes and after load.
- Planes: `AirportGoToNextPosition` hands a plane whose airport is modular to a new mover (`aircraft_modular.cpp`).
  The mover keeps its own phase, goal and tile path in new saved `Aircraft` fields. It also sets the classic `state`
  to the nearest classic value (FLYING, LANDING, TERM1, HANGAR, TAKEOFF), so window text, sounds, NewGRF variables and
  the range check read right.
- Reservation: a tile's bit in the map, the holder found from the planes' saved paths. Runway holds sit on the cached
  runway. After load both rebuild from the planes, walked in index order.
- Game state: movement, reservation, wind (from `_random`, saved). Client only: markings, lights, reach marks, drag
  ticks.
- Save: under `XSLFI_PEEPS`, each version recorded in docs/peeps-save.md. Another session bumps it too, so the
  branch that merges second renumbers.

## Steps

Each step ends with a screenshot for the user, then its tests, then a merge into `peeps`. A screenshot is deleted
once the user has seen it, so none is listed here.

1. Pieces on the map. Tile kinds, build and remove commands, the toolbar, joining, one height with levelling, catchment
   and walk zones from terminals only, the spread exemption, placeholder paving from the base set's airport sprites,
   land info, save and load. A test console command builds a scripted airport.
2. Planes move. Buying in a hangar, orders to a modular airport, the ground mover with reservation, stands, loading,
   pushback, then the plain air side: line up, take off, fly, circle, approach along the runway, land, turn off.
3. Air traffic control. Runway holds and turn-taking, the nearest runway, wind and direction with the one-way
   fallback, take-off and landing rolls, runway length per plane.
4. Look in code. Runway and taxiway markings, hold lines, numbers, night lights, approach lights, the windsock, drag
   ticks and approach strips, reach marks (pick C).
5. Art from Gemini. Paving, terminal with jet bridges, tower, hangar, fuel farm, and a pushback tug and apron bus drawn
   from the plane's state, no vehicles.
6. The rest. The noise dent, slower boarding at remote stands, base airports off the toolbar, the fuel farm's tank
   once company fuel is built. Staff counts are not this build's: the transport staff rebalance (company-jobs.md)
   sets them from the cached stand and runway lists, so those lists stay.
7. Diagonal runways and taxiways.

## Progress

- Step 1: merged into `peeps` 2026-11-16. Code map in docs/airports-code.md.
- Step 2: merged into `peeps` 2026-11-17, save version `XSLFI_PEEPS` 77. Code map in docs/airports-planes.md.
- Step 3: merged into `peeps` 2026-11-17, save version `XSLFI_PEEPS` 83. Code map in docs/airports-atc.md.
- Step 4: merged into `peeps` 2026-11-17 at 3965336ef0. Saves nothing. Code map in docs/airports-look.md.
- Step 5: merged into `peeps` 2026-11-17 at 9a13934032. Saves nothing. Wiring in docs/airports-look.md Art and Props.
  Step 10 replaced its art.
- Step 6: merged into `peeps` 2026-11-17 at 70933169d9. Saves nothing. Code map in docs/airports-rest.md.
  The fuel farm's tank came with company fuel (docs/peeps-fuel.md).
- Step 7: merged into `peeps` 2026-11-17 at fe35bd5a8f. Saves nothing (`m8` bits 8..10). Code map in
  docs/airports-diagonal.md. A plane leaves a diagonal runway only at its end
  pieces.
- Step 8, leftovers: merged into `peeps` 2026-11-17 at f079b4cce0. Diagonal numbers in a pixel font, the drag's
  length in runway tiles, 2 px lamps, straight runway crossings, test lines on small modular airports. Saves
  nothing (`m8` bit 11).
- Step 9, strips and fixes: merged into `peeps` 2026-11-17 at f89c28a803. Taxiways are code-drawn strips with curved
  edges on the land's grass, the runway is near the motorway's tone, planes cross a painted corner on the diagonal, the
  sign clears the buildings, the apron bus clears wings, failed test lines remove what they built. Saves nothing.
- Step 10, colour and matched art: merged into `peeps` 2026-11-17 at 35c9f533ca. Buildings draw in the owner's company
  colour, their glass lights at night, and the four terminal sides and the hangars
  are one building drawn on Seedream from a mirrored master pick (docs/sets-airport.md Masters). Saves nothing.
- Step 11, even night glass: merged into `peeps` 2026-11-17 at 166986bfb1. All airport glass lights evenly on a warm
  ramp that follows the art's shading (docs/airports-look.md Building windows), which replaces Step 10's rooms lit by
  hash.
  Saves nothing.
- Step 12, toolbar icons: merged into `peeps` 2026-11-17 at 2936c2698b. The six piece buttons got icons. Step 13
  replaced them. Saves nothing.
- Step 13, generated toolbar icons: merged into `peeps` 2026-11-17 at b6e2f86a27. Seedream draws the six icons.
  Step 14 restyled them. Saves nothing.
- Step 14, legible icons in the stock look: merged into `peeps` 2026-11-19 at c0680999ec. Code-drawn layouts fix what
  each icon shows, Gemini restyles them muted and gritty like the base game's, and blind readers check each set
  (docs/sets-airport-icons.md Toolbar icons). Saves nothing.
- Step 15, a terminal icon that reads: merged into `peeps` 2026-11-19 at 80c82e358d. The terminal is a glass fronted
  hall with a plane parked at its front, no tower. Saves nothing.
- Still refused: a diagonal runway crossing any runway. Straight runways cross mid runway
  (docs/airports-atc.md Runway crossings).
- Step 1's tests ran on the old `ai4sets.sav` (`git show 50248ba:tools/testbase/ai4sets.sav`), where the scene sits
  at 506,675.
- Step 2's tests ran on `standing.sav` seed 3 (main repo 04bec36), where the first modular airport built is station
  186 and company 1's first planes are vehicles 155, 157, 159, 161 and 163 (engine 315, which flies 112 tiles and refuses 387). Flat sites
  come from `peeps_airport find`: the scene's two airports at 380,294 and 384,406, a third 12x5 site at 412,331, and
  one out of range at 553,640.
- Passengers need homes inside both terminals' catchments. Airports at 309,486 (town 0) and 407,524 (town 18) carry
  peeps, 68 delivered in 2 months with 3 planes. The flat sites above sit in open country and carry none.
- Staff: `peeps_stations` counts 12 jobs for the 7 staffed tiles of the test airport.
- Plane crashes are off by default since 2026-11-17, by the user's wish. A save keeps the value it was made with, so
  a test on an older save that counts planes still sets `plane_crashes 0`.
