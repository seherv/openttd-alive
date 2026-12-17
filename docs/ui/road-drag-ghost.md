# Road and airport drag ghost (2026-12-01)

While a road drag is held, the road it will build shows faded on the map, inside the drag's tile borders
([roads-diagonal.md](../roads-diagonal.md) Tool). An airport drag does the same since 2026-12-16 (Airport drags
below). Read before changing what either drag shows, their build commands' map writes, or how the viewport queues a
tile's ground.

## Decisions (user, 2026-12-01)

- Look: the road's own colours at about 60% over the scene, with no lift toward white. The tunnel ghost's rule
  (lifted, fainter) stays for vehicles under the ground.
- Joins: the exact result. Bends into straights, pairs, junction tiles and the spill onto neighbour tiles show as they
  will look once built, the changed ends of roads already there included.
- Ground: what the road looks like right after it is placed, so the red-brown earth of fresh works shows faded too.
  The game grows that earth back to grass or pavement on the tile's next tile loop, within 256 ticks.
- Tools: every road drag on Street, Road and Motorway, so Road N-S, E-W, X, Y and Autoroad. A straight motorway drag
  shows its ghost under the outline with arrows it had before, and a diagonal one shows its way by an arrow pair on
  every piece of the ghost (user, 2026-12-12: "i want straight roads, straight motorways, diagonal roads and
  diagonal motorways to have ghosts while building them"). A tramway's X, Y and Autoroad drags show the track too, on
  bare land and on a road (user, 2026-12-12: "and yes trams get ghosts too"). A removal drag shows no ghost.
- A drag that builds less than it marks: the first refused tile's border turns red in place of the white one,
  and the drag tooltip adds the command's own reason under the length ("yeah red border with reason is fine"). The
  reason is cut to its first sentence, with no line saying the drag stops, since the red tile says so ("the
  tooltips are extremely long, reduce them a bit", user, 2026-12-01). A one-tile click that is refused shows both
  too.
- Route: the most complete and correct one that is also robust and fast, so a trial of the real command, not a second
  copy of its rules and not a view the drawers read through.

## How it works

- When the drag changes, the tool runs the command it will post as a trial (`RoadBuildTrial`). The command's test
  run checks each tile as always, then writes that tile's map bits, so the next tile's check reads them as it reads
  a real build's. The trial saves each tile before its first write and puts all back when it closes.
- A test pass inside a command that a writing pass follows holds the trial's writes back
  (`RoadBuildTrial::Pause`), so the slip one-ways of a peel drag are not flipped twice. A tile the build converts to
  the dragged road type gets that type in the trial too (`TrialConvertRoad`).
- While the trial stands, the real tile drawers draw the written tiles and the 2 tiles round them into a scratch
  list (`ViewportCaptureTileScene`). The same tiles are drawn again after the trial closes. The ghost is each
  ground sprite the trial added. `drag_ghost.cpp` holds it for every tool, `road_ghost.cpp` runs a road's trial. An
  industry's is in [fund-window.md](fund-window.md).
- A frame adds a tile's ghost sprites to that tile's own ground while the tile draws, with the faded rule
  (`GhostRule::Planned`). So a house or vehicle standing in front covers the ghost, and the night grade darkens it
  with the rest of the ground. The draw never writes the map.
- A foundation and the first ground a tile draws, its land, go under the tile's border and the rest over it, so the
  road's surface, markings and crosswalks run across the borders. A stock straight or junction is one sprite with
  its verge, so it counts as land and stays under the border. By night the borders are drawn after the grade, over
  everything.
- A trial runs where test runs already write and restore tiles for the traffic light check
  (`RoadLightBuildError`): on the main thread, between frames, with the game loop locked out.
- A command that stops a drag early calls `RoadBuildTrial::Refuse(tile, cost)`, which keeps the first tile and its
  error text. `PlanRoadGhost` returns both in its `DragGhostPlan`. `DrawTileSelection` reads the tile's mark
  (`DragGhostMark`) and the tooltip takes the reason through `SetMeasurementNote` (`viewport.cpp`), which shows with
  the length tooltips switched off too. The Ramp tool puts its own marks and label there ([ramp-tool.md](ramp-tool.md)).
- A road dragged across a motorway shows its bridge. `CmdBuildBridge` writes a road bridge's heads and the span over
  the tiles between in an open trial, and the ghost draws it over the map as it does an airport's buildings. Of the
  standing sprites only the bridge's show.
- Before the capture the trial takes up the dead pieces the game would
  ([roads-diagonal-dead-pieces.md](../roads-diagonal-dead-pieces.md)), so the ghost shows no stub the build drops.
- A motorway drag's trial runs `CmdBuildMotorway` with the flow the mouse-up will post (`RoadGhostDrag::flow`). Its
  steps write through `BuildRoad` and `ReshapeMotorwayTile`. `RoadBuildTrial::Laid` tells the piece drawer which
  pieces the drag lays, so only those take the ghost's arrows.
- A held drag plans again when it changes or every 500 ms, about 0.15 ms a plan and under 0.7 ms for the longest
  measured. No ghost shows when the command fails or the company cannot pay.

## Airport drags

- Runway, taxiway, terminal with its stands and stand drags show a ghost. A hangar or fuel farm builds on the press,
  as a road depot does, and has none. A removal drag has none either.
- `AirportBuildTrial` (`airport_trial.h`) is the trial. The test run of `CmdBuildAirportPieces` ends in
  `LayTrialAirport`, which writes the planned pieces and levels their corners. Its `TileTrial`, which an
  industry's trial has too, keeps each tile it writes and puts all back when it closes. It makes no station,
  so a new airport's pieces carry an invalid index and the runway drawers ask the trial for its runways
  (`RunwaysOfAirportAt`).
- The whole airport is captured, not only the drag, since a longer runway moves its numbers and touchdown bars and
  a new stand grows a jet bridge.
- Buildings show too (`TileSceneSprite::standing`). They draw over the map, as does ground the drag raises or
  lowers, so a tree or house in front of a terminal does not cover its ghost.
- The trial asks for money by the least the drag can cost, as the build does. The estimate can read higher, since it
  clears a tile once for each corner it levels (`DoCommandFlag::QueryCost` skips the check on the estimate).
- The command builds all of a drag or nothing, so a refused drag shows no ghost: the tile that stops it turns red,
  or the drag's end when the refusal names no tile.
- A plan took under 0.8 ms on a 17 tile runway (2026-12-16).

## Limits

- The red border is drawn on the ground like the white ones, so a building on the refused tile hides its far edges.
- A straight drag skips a start it cannot build on and builds on past it, so that tile takes no red border. Only
  the tile where the drag stops does.
- A trial never clears a tile. Where taking up dead pieces would leave a tile with no road, the ghost keeps them.

- The ghost adds sprites and cannot take one away. Where the build replaces a sprite, as a straight that becomes a
  junction, the old one shows through the faded new one at about 40% until the mouse is let go.
- The ghost shows ground sprites and a foundation the build adds. Lamps, signs, a tramway's wires, a field's fences
  and other standing sprites change only with the build.
- A stock straight road sprite holds its grass verge, so on land that is not grass the ghost tile shows faded grass
  round the road.
- A trial writes plain road tiles and level crossings. Road added onto a bridge, a tunnel or a drive-through stop
  already there is not ghosted.
- A crosswalk lies on its tile's edge, right where the border lines run, so a ghost junction's crosswalks are hard to
  tell from the borders.
- A motorway's lanes and edges are no land sprite, so they lie over the drag's tile borders, which show through
  them dimly. An ordinary straight is land, so its borders lie on top at full white.
