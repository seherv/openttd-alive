# Airport tool

Discuss opened by the user 2026-11-14: how players build modular airports (docs/design/custom-airports.md, direction
C). The build started 2026-11-16 (docs/design/modular-airports-build.md). Our own art and logic, no port (custom-airports.md Own
build). How planes share runways and taxiways is docs/design/air-traffic-control.md.

## The user's asks

- Terminals placed like bus stations: each tile is a gate, so a longer terminal has more gates.
- Taxiways and runways with their proper lights and markings.
- One generic hangar, placed anywhere inside the airport where the player decides.

## Decided (user, 2026-11-14)

- Gates, C: one terminal drag builds the building row and the stand row in front, each column a gate with a jet
  bridge. A stand tool adds stands on the far side (a pier) or apart from any terminal (a remote stand).
- Remote stands: a stand touching no terminal boards by apron bus, slower than a jet bridge.
- Pushback tug: a stand is a dead end, a tug pushes the plane back onto the taxiway, then it taxis forward.
- Markings in code like the motorway lane arrows: threshold stripes, runway numbers, touchdown marks, centreline
  dashes, taxiway centrelines and hold lines. Paving, buildings, hangar and tug from Gemini.
- Hangar: standard. The plane vanishes inside like any depot and any number fit. The door faces a taxiway.

## Decided (user, 2026-11-16)

- No ready-made layouts. Every airport is built piece by piece, the way road networks are.
- Only terminal tiles collect passengers. Train and bus stops go near a terminal, or join the airport's station, which
  hands peeps across with no walk.
- Fuel farm: a placed tile that works as the depot tank of company fuel (docs/design/town-needs-vehicle-wear-and-fuel.md
  Checkpoint: company fuel). The user's "fuel pipeline" was that form. Fuel the company delivers to the airport's
  station fills it, planes fill at their hangar service, and a full tank cuts their fuel cost line to zero.
- Noise, for now: homes under a runway's approach, either end, dent the company's rating in their town a little,
  capped and shown as a cause. No new rule blocks building, the council's airport limit stays as it is. The council's
  whole role is being reworked in the session "Local authority improvements" (user), which may change this.

## Fit against the engine

- A plane sprite fills a tile, so a gate is two tiles: the terminal building with catchment and the stand in front.
- Lights fit the day and night lights (docs/design/day-and-night.md), code-drawn heads and ground pools: runway edges
  white, threshold green, ends red, taxiway edges blue, centrelines green. A tower beacon can cycle the lighthouse
  colours, which already stay lit at night.
- Taxiways turn in 45 degree pieces like rail. A right-angle turn on one tile and a straight taxiway's join onto a
  diagonal piece draw smooth arcs in the strip and the centreline.
- Approach lights run about 3 tiles past a runway end, outside the airport. Either the airport owns those tiles or
  the lights draw over whatever stands there (night lights are client-only lists, so either draws).
- Runway numbers from the map's top corner as north: a runway along X reads 05/23, along Y 14/32, L and R for
  parallels.
- Our plane set has no helicopter, so the toolbar has no helipads.
- A station's spread (default 12 tiles) covers every station tile, so a 10-tile runway leaves almost no room for a
  train station joined to the airport.

## Breaks elsewhere

- Company jobs (docs/design/company-jobs.md) give 1 staff per airport tile, so a 60-tile apron would hire 60. A
  modular airport needs staff from gates, hangars and the tower instead.
- Walk zones flood from passenger tiles, so peeps walk to the terminal, never to a runway end, once only terminal
  tiles carry catchment.

## Decided from Claude's defaults (user, 2026-11-16)

- Tool shape: one-step tools. Drag a runway, drag a taxiway (joins like roads), drag a terminal, place a stand, click
  a hangar or fuel farm.
- Base game airports: hidden from the toolbar once modular airports are in. Stock AIs are not welcome (AGENTS.md), so
  nothing else needs them. Their code stays until it gets in the way.
- One paving, asphalt.
- Runway lengths at the real 310 m a tile, since they end up close to the base game's runway sizes.
- Station spread: runways and taxiways don't count toward it, so a joined train or bus station fits beside the
  terminal.

## Toolbar round (2026-11-16)

Picked: C (user, 2026-11-16). Every direction shared these parts, and C keeps them:
- One bar like the rail and road toolbars: Runway, Taxiway, Terminal, Stand, Hangar, Fuel farm, then Demolish and
  Remove. Hotkeys 1 to 6, each tooltip names its key. Remove turns Taxiway, Stand and Runway into their removers, as
  on the rail bar. Built: 7 demolish, R remove, F flips a terminal drag's side, hotkey group `modular_airtoolbar`.
- A piece built next to an airport joins it, and one that links two airports makes them one
  ([../airports-joining.md](../airports-joining.md)). Ctrl picks which station or starts a new one, as stations do.
- One airport, one height. Its first piece sets the height, and every later drag levels its tiles to it, the levelling
  priced in the drag's cost. Runways run along X or Y, or diagonally on half-tile tracks (Diagonal runways below).
- Hold lines draw themselves where a taxiway meets a runway, approach lights past each end, a windsock beside each
  runway. No tower tool: the first terminal draws a tower on its end tile.
- Terminal drag: the stands go on the side with a taxiway, else the side facing a runway, and a key flips the side
  before the button is let go. The coverage view shows while Terminal or Stand is active, as for any stop tool
  (coverage-view.md).
- Stand: click, or drag a row. One touching a terminal gets a jet bridge, else it is remote. Hangar and fuel farm:
  click, the door faces the nearest taxiway.

```
 Airport construction                                                       x
 [Runway] [Taxiway] [Terminal] [Stand] [Hangar] [Fuel farm]   [Demolish] [Remove]
```

The directions differ in how much the map tells you while you build.

- A, numbers at the cursor. Ghosts of the pieces, red where they can't go, and one tooltip like the corridor deal's.
  A broken layout shows only once a plane waits at it.

```
 dragging a runway                             tooltip at the cursor

  .   .   .   .   .   .   .   .   .            Runway 7 tiles, 2.2 km
  .  [05==========================23]   .      Fits up to A320 and E190
  .   .   .   .   .   .   .   .   .            3 homes under its approaches
                                    ^          €52,400 with levelling
```

- B, marks on the ghost. The runway ghost carries a tick at each plane's length (ATR 42 at 4, A320 and E190 at 7,
  A330 at 9, 747 at 10), lit once reached, the next ones faint past the cursor. Approach strips run past each end
  with the homes in them tinted. Stands show their gate numbers. The tooltip keeps only length and cost.

```
 dragging a runway to 7 tiles

                     ATR 42    A320 E190  A330 747
                        |           |       :   :
 h* ::: [05=============|=========23] ::: h*
                                    ^

 ::: approach strip   h* home in it, tinted   ^ cursor

 dragging a terminal to 4 gates

  [T] [T] [T] [T]
  (1) (2) (3) (4)
```

- C, B plus reach marks. While the bar is open, every stand, hangar and runway end on the map carries a mark: none when
  planes can get between it and the rest, red when they can't, amber on a runway end no taxiway reaches, since that
  runway then works one way whatever the wind. The check reruns when a piece changes, on the client only.

```
 the map while the bar is open

    [T] [T] [T] [T]
    (1) (2) (3) (4)x
  +--+---+---+
  |          |
  |         [H]
  |
 [05]=========================[23]~

 x  stand 4: no taxiway in front of it
 ~  end 23: no taxiway reaches it, so the runway works one way only
 the hangar and stands 1 to 3 are reached, so they carry no mark
```

Why C: a plane that can't reach a runway just waits, and in A and B nothing says why until it has sat there. C
shows the gap while the pieces are being laid. Its cost over B is a small reach search per airport.

Built (step 4, 2026-11-17): C as above, code in [../airports-look.md](../airports-look.md). The ticks label up to two
plane names then +N, the strips are 3 tiles long and 3 wide with the homes in them drawn blue, and gate numbers
read (1), (2) in the airport's stand order. Reach marks are red or amber corners on the piece, shown only for the
local company's airports. Hold lines sit where a taxiway ends, turns or crosses at a runway, not along a taxiway
running beside one.

Built (step 5, 2026-11-17): pieces draw the Gemini art ([../sets-airport.md](../sets-airport.md)). A terminal row ends
in the tower on its camera end, each stand at a facing terminal gets a jet bridge, and a remote stand is plain apron
where an apron bus waits by a loading plane. A plane in pushback shows a tug at its nose in company colour. Windows
stay dark at night.

## Diagonal runways (user asked, 2026-11-16)

- Possible. Planes already turn in 45 degree steps and fly diagonally, and taxiways get 45 degree pieces like rail, so
  the ground mover takes a diagonal runway as it takes a diagonal taxiway.
- A diagonal runway runs left to right or top to bottom on screen and reads 09/27 or 18/36. It lies in half-tile
  pieces like diagonal rail, each about 0.7 of a tile long, so a runway as long as 7 straight tiles takes 10 pieces.
  The other half of each tile stays grass.
- Cost: the paving and the code-drawn markings in two more directions, a runway tile holding half a runway, and the
  approach and noise strips on the diagonal.
- Default (Claude): straight runways first, diagonal runways and taxiways as the airport build's second step. It
  serves the user's reason for modular airports, an airport that takes the shape of the land.
- Built (step 7, 2026-11-17): runway and taxiway drags snap to X, Y or either diagonal as autorail does, code in
  [../airports-diagonal.md](../airports-diagonal.md).
- Drags look like road drags (user, 2026-12-16: "it should be just like roads/motorways and have ghosts and square
  tiles"): white borders round whole tiles, and a faded ghost of the runway, taxiway, terminal or stands
  ([road-drag-ghost.md](road-drag-ghost.md) Airport drags).

## Toolbar icons round (2026-11-17)

Picked: B (user, 2026-11-17). The six piece buttons show icons like the rail and road toolbars, each piece small in the
game's own view, with a plane lifting off the runway and one parked on the stand. Each tooltip keeps its piece's name
and hotkey. Dropped: A (the pieces alone) and C (flat symbols from above, "out entirely").

Built (2026-11-17): Seedream draws them as tall isometric objects that fill the button like the stock icons, then
redraws them as pixel art on the 20 pixel grid. How is in [../sets-airport-icons.md](../sets-airport-icons.md) Toolbar icons.

Restyled (2026-11-18): the user found the Seedream icons "too cartoony", not the look of the other toolbars' icons.
Gemini redrew them darker, muted and gritty, with real materials, matched to the stock icons' measured tone and
texture.

Made legible (2026-11-19): the user could not tell the runway from the taxiway. Code-drawn layouts now fix what each
icon shows: a long straight runway slab with white dashes and a small plane lifting off, a taxiway bending in an L with
a yellow line, and a stand pad with a yellow box round a small parked plane. Each set goes through blind legibility
and style readers before the user sees it ([../sets-airport-icons.md](../sets-airport-icons.md) Toolbar icons).

Terminal redrawn (2026-11-19): the user still could not read the terminal. It is now a long glass fronted hall with a
small plane parked at its front, no tower.
