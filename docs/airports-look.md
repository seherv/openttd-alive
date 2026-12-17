# Airports look

The look of modular airports: the art each piece draws, the pushback tug and apron bus, and the code-drawn runway and
taxiway paint, windsock, night lights, approach lights and the toolbar's build marks. Steps 4 and 5 of
[design/modular-airports-build.md](design/modular-airports-build.md), picked in [ui/airport-tool.md](ui/airport-tool.md).
The pieces are in [airports-code.md](airports-code.md). Read this before changing the art's wiring, a prop, a mark, a
light or the build view.

## Rules

- Client only. Nothing here writes game state, draws from a random source or is saved. The caches rebuild from the
  piece lists, so a joining client and a loaded game draw the same.
- One read goes the other way: the mover cuts a taxiway corner where `IsTaxiwayTurn` finds a turn, so a change to
  the arm or turn rules (`GetTaxiArms`, `GetTaxiwayShape`) moves planes and needs a same test.
- Red and amber mean only "cannot be reached" and "one way only". No mark animates.
- Numbers take the map's top corner as north: a runway along X reads 05/23, along Y 14/32. Parallels get L, C and R
  from the pilot's seat, the outer two L and R.

## Sprites

- `tools/airport_marks/airport_marks.py` draws them into `media/baseset/airport_marks.grf` (152 sprites,
  `SPR_AIRPORT_MARKS_BASE` in `table/sprites.h`, loaded by `gfxinit.cpp`). Rerun it, never edit its output:
  `uv run --with pillow --with numpy airport_marks.py --jgrpp <checkout> [--preview <png>]`.
- Ground marks are white and yellow paint with the base set's grain, at 1x, 2x and 4x zoom. Each is drawn in its own
  frame: u from the back edge along a direction, v to the pilot's right.
- Order: runway edges, centre and touchdown by axis; threshold, number (plain or lettered) and letter by landing
  direction; taxiway arm, curve, hold line and stand mark by direction; the windsock by `Direction`; length ticks by
  direction, lit and faint; the red and amber reach corners; the diagonal marks ([airports-diagonal.md](airports-diagonal.md))
  but their taxiway halves; a straight taxiway's bend onto a diagonal piece by side, left then right; then the halves.
- Taxiway lines (`Line`, `Arc`, `world_strokes`) are strokes in tile units, widened by how much of the screen they
  cross, so a line keeps one pixel's weight in every direction. The curve is an arc of half a tile about the corner.

## Paint

- `DrawModularAirportMarks` (`airport_look.cpp`), from `DrawTile_Station` before the piece's buildings, over the
  art's paving (Art below).
- Runway: edge lines always. Its first and last tile get threshold stripes, the number of the way planes land there
  and the letter; the others a dashed centreline, with touchdown bars on the second tile from each end of a runway of
  4 or more. `FindRunwayOver` finds the runway in the station's list, so a runway's paint follows its length.
- Taxiway: an arm towards each side where the centreline goes on (`IsTaxiArm`): a taxiway, a runway, a stand's back,
  a hangar's or fuel farm's door. Exactly two arms at right angles, neither onto a diagonal piece, draw one curve
  instead, and an arm onto a diagonal piece bends to meet it. A taxiway tile that runs on both ways beside a runway
  gets no arm into it unless a taxiway waits across the runway (`GetTaxiArms`), so hold lines show where a taxiway
  ends, turns or crosses at a runway, not along a parallel one. Since that reads two tiles away, a built or removed
  piece redraws airport tiles two steps out and the four across its corners (`MarkAirportNeighboursDirty`).
- A hold line sits on the taxiway side of each arm into a runway. A stand gets a lead-in line and a stop bar by its
  nose, and a hangar or fuel farm the centreline through its door.
- Windsock: on each runway's second tile (its only one when 1 long), at its back edge, pointing with `_airport_wind`.
  `SetAirportWind` marks every windsock dirty when the wind turns (`MarkWindsocksDirty`).

## Lights

- `ForEachAirportLamp` lists a tile's lights: runway edges white, thresholds green and runway ends red, taxiway
  centrelines green along the arms and on a turn's arc, taxiway edges blue on the strip's edges (Taxiway strip),
  approach lights white.
- Heads: `AddAirportLightHeads`, from `ViewportAddLandscape` for every tile drawn at night up to `Out2x`. The runs
  hang on an empty bounding box one unit high at the tile's lowest corner (`ViewportAddAirportLightHeads` in
  `viewport.cpp`), so a plane, a vehicle on a slope or a house nearer the viewer hides them. Two game pixels wide a
  light, two tall too for a large one, and one screen pixel zoomed out. One pixel was lost at normal zoom.
- Pools: `AddAirportNightGlows`, from `AddTileNightGlows`, kinds `AirfieldWhite`, `AirfieldGreen`, `AirfieldRed` and
  `AirfieldBlue` in `NIGHT_GLOW_LOOKS`, small and faint beside a street lamp's. Only some lights cast one.
- Approach lights: 3 tiles past each end of a runway planes can land on (`IsModularRunwayLandable`), a centre row with
  a crossbar on the first tile, over whatever stands there except an airport, checked when drawn since another
  airport may build there later. A house there hides the heads but its pool still shows.
- Building windows: `AddAirportNightWindows` (`night_lights.cpp`), from `ViewportAddLandscape` for a modular airport
  tile while buildings are not see-through. The art cuts its glass only to sea green slots 96 to 103
  (`IsAirportGlassPixel`). All of it is lit all night, each pixel in the colour of `NIGHT_AIRPORT_GLASS_COLOURS` for
  its own slot, a warm ramp from dark to light, so frames, mullions and grain stay visible in the light
  (`ReadShades`). Jet bridges stay dark, since their glass rims the whole outline in the views from behind. No hash
  and no clock: rooms lit by hash in flat colours read as blotches on a glass hall (user, 2026-11-17). Client-only,
  drawn from the sprite alone, so a joining client draws the same.

## Client caches

- `_airport_looks`: each station's runway list as last drawn and its reach marks, for the redraws a change needs.
  `_approach_tiles`: every approach light tile in tile order. Neither is saved.
- `UpdateAirportLook(st)` rebuilds a station's entry after `RefreshModularAirportPieces` and for every station in
  `AfterLoadModularAirports`. It redraws the old and new runways and approach tiles, since a runway's paint and
  lights depend on the whole runway and its parallels. `ClearAirportLook` runs in `InitializeGame` and on load.
- A dedicated server keeps no look.

## Build view

- Reach marks while the toolbar is open (`SetAirportReachShown`): red corners on a stand or hangar planes cannot taxi
  between and a runway, amber on a runway end no taxiway reaches, so the runway works one way only.
  `GetModularAirportReach` (`aircraft_modular.cpp`) finds them with the mover's own path search, computed when first
  drawn and dropped on any change. Only the local company's airports show them.
- Runway drag (`SetAirportBuildPreview`, from `OnPlaceDrag`): a tick at each runway need of the planes the company can
  buy, lit once the drag reaches it and faint past the cursor, labelled with up to two plane names, the shortest
  first, then +N, yellow when reached and grey past it. Approach strips 3 tiles long and 3 wide past both ends,
  washed blue, and the houses in them drawn blue (`GetHouseForcedPalette` in `newgrf_house.cpp`, for both house kinds).
- Terminal drag: each new stand shows its gate number, its place among the airport's stands in tile order.
- Labels go in `AddAirportBuildLabels` at classic draw phase 1, small font, up to `Out2x`.

## Art

- `airport_art.grf` (made and slotted in [sets-airport.md](sets-airport.md)) loads at `SPR_AIRPORT_ART_BASE`, after
  the marks. Normal zoom only, so other zooms scale it, as they do the ITL houses.
- `GetAirportPieceLayout` (`airport_modular.cpp`) picks each piece's ground and building. Runways get runway asphalt,
  terminals their side's ground with its landside strip, taxiways and diagonal pieces the land's grass, snow or
  desert as other station grounds pick it (`GetAirportLandLayout`), every other piece apron concrete.
- Terminal: the mid building, or the end building with the tower on top when the next tile towards the camera (SE for
  a row along X, SW along Y) is not a terminal of the same side and station (`IsTerminalRowEnd`). A row cut in two
  gets a tower on each part.
- Stand: a jet bridge when the terminal ahead of its nose has its stands facing it (`HasJetBridge`), else plain apron.
  A stand with no bridge is remote (`IsRemoteStand`) and gets the bus. Build refuses a drag that leaves a stand nosing
  into a terminal's landside or end wall (`STR_ERROR_AIRPORT_STAND_FACES_WALL`).
- Hangar by door, the fuel farm one look. The row end and the bridge read the next tile, which
  `MarkAirportNeighboursDirty` covers.
- Boxes: `ArtBuilding` anchors each sprite at the tile's north corner, so a box moves only the sorting. A hangar whose
  door faces the camera (se, sw) gets a box 10 units deep: a plane in the door draws over it until its middle is 5
  units inside, and one passing the hangar's side sorts behind it, though a wingtip past the box can still cross the
  hangar's corner. The sorter keeps the order when any one axis says behind, so no depth gets both cases right.
- Company colour: every building (terminal, end, tower, bridge, hangar, fuel farm) sets `PALETTE_MODIFIER_COLOUR` in
  `ArtBuilding`, so its palette 198 to 205 stripes draw in the owner's colour. Grounds draw with `PAL_NONE`.
- Night: the art takes the night palette, and the buildings' glass lights (Lights, Building windows).

## Taxiway strip

- `DrawTaxiwayPaving` lays an asphalt strip 10 units wide (of 16) on the centreline over the grass, from layers in
  `airport_art.grf` drawn before the paint. `GetTaxiwayShape` reads the tile and its neighbours on every draw.
- Each side of a straight taxiway is a `TaxiSide`: `None` (grass beyond, the strip's edge), `Arm` (into a taxiway),
  `Throat` (into a runway, stand, hangar or fuel farm, flaring to the whole edge with rounded inside corners), `Band`
  (no arm, but a straight piece of the airport beyond, so the paving reaches the edge), or a bend onto a diagonal piece.
- A curve's strip is an arc about the inner corner, edges 3 and 13 units from it, so a plane cutting the corner on its
  path stays on asphalt. A turn with a band beside it keeps square paving, since a band joins only a straight strip. Other tiles draw a hub disc in the middle, which rounds a dead end, and a half strip to each
  arm. Two joined sides at right angles get a fillet of 3 units at their inner corner, at a T and a cross.
- Fill: a corner whose two sides are paved and whose tile across the corner is a straight piece of the airport is
  paved whole, so a block of taxiway tiles or a taxiway beside a row of stands reads as one apron. A turn whose corner
  fills keeps its arc line on square paving.
- A diagonal piece draws half a strip to each edge it joins and a rounded cap at an edge it does not. Into a straight
  piece the strip and line bend to meet the edge square, the arc starting 4 units before the edge (radius 9.7), and
  the straight taxiway draws the bend's other half. A turn between two diagonal pieces stays a corner.
- Lights: blue pairs 4 units out on each `None` side, on the hub's disc where the strip rounds off; on a curve three
  on the outer arc and one on the inner; on a diagonal piece one each side on a half that joins. None stand on a band
  or throat, and a diagonal cap gets no green.

## Props

- `AddAirportProps` (`airport_look.cpp`), from `ViewportAddVehiclesIntl`, draws the pushback tug and the apron bus
  from a plane's state in its owner's company colour. No vehicle, nothing saved.
- Tug: during `Pushback`, under the nose (`PlaneHalfLength` from the sprite's width, less `TUG_BACK`), facing the
  plane. It sorts on a box just in front of the plane's, since under a plane facing away its own box hides it.
- Bus: while the plane loads in `Stand` at a remote stand (`IsRemoteStand`, where loading runs at half speed), left of
  the nose by the front door. Its tail stays ahead of half the way to the nose (`BUS_HALF_LENGTH`), since the wing
  spans the middle third of every plane in our set, so the sprite's width places it clear of the wingtip.
- Redraws: `AirportPropMargin` widens a grounded modular plane's redraw and the viewport's vehicle search by
  `AIRPORT_PROP_REACH`. A taxiing plane gets it too, since it reaches its stand and gets its bus in one tick, and
  `Vehicle::LeaveStation` redraws an aircraft so its bus goes with the loading. A wreck keeps the margin, so a
  plane flooded at its stand takes its bus with it, and `PlanGroundTaxi` redraws a plane entering `Pushback`.

## Testing

- Build a scene on `standing.sav` with `peeps_airport 1 build` lines: two parallel runways with a taxiway crossing
  one, three parallel 4 tile runways joined at one end, a coastal runway, one at a town's edge. Under SDL on Xvfb,
  grab each with `peeps_night 720` and `120`, `peeps_airport wind <dir>` in four directions, `zoomto` 0 to 5, then
  open the toolbar (shift+F10) and hold runway and terminal drags with xdotool, including one off the map's edge.
- Remove pieces under the reach marks while the toolbar is open, and the whole airport, to check nothing stale draws.
- Art: `peeps_airport when pushback 0 "pause"` stops on a tug, and `when taxi 0 "pause"` on a plane leaving the
  hangar it was bought in, at its door. Removing an airport's terminals makes its stands remote,
  so the next plane to load there shows the bus.
- Check paint and lights in crops through `tools/peek.py`. A change to `airport_marks.py` checks its `--preview`
  sheet first.
