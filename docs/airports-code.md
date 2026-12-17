# Airports code

Modular airports in `jgrpp/src/`: airports built piece by piece, the pieces on the map and their commands
([design/modular-airports-build.md](design/modular-airports-build.md) step 1). How planes move on them is in
[airports-planes.md](airports-planes.md). The tool is [ui/airport-tool.md](ui/airport-tool.md), the design
[design/custom-airports.md](design/custom-airports.md). Read this before changing an airport piece, its commands or
any code that walks an airport's tiles.

## Files

- `airport_modular.h`: `ModularAirportPieces` (the cached lists), `ModularRunway`, `MODULAR_AIRPORT_MAX_SPAN`
  and the entry points the station code calls.
- `airport_modular.cpp`: `CmdBuildAirportPieces`, `CmdRemoveAirportPieces`, `RemoveModularAirportPiece`, the list
  rebuild, the stand side and door picks, the nearest town for noise, and the placeholder layouts.
- `station_map.h`: the map accessors (`IsModularAirportTile`, `GetAirportPieceKind`, `GetAirportPieceDirection`,
  `IsAirportPieceTile`, `IsAirsidePieceTile`, `SetAirportPiece`). `station_type.h` holds `enum class AirportPiece`.
- `station_cmd.cpp`: the hooks. `DrawTile_Station`, `GetTileDesc_Station` and `ClearTile_Station` branch on
  `IsModularAirportTile`, `AirportGetNearestTown` hands a modular airport to `ModularAirportGetNearestTown`, and
  `BuildAirportStationPart` wraps the file's static station helpers.
- `airport_gui.cpp`: the "Airport construction" toolbar (`BuildAirToolbarWindow`), its drags and the terminal flip.
- `airport_look.h` and `airport_look.cpp`: the code-drawn look, its client caches and the build view's marks
  ([airports-look.md](airports-look.md)).
- `aircraft_modular.h` and `aircraft_modular.cpp`: the mover and the tile holds ([airports-planes.md](airports-planes.md)).
- `peeps/peep_airport_console.cpp`: `peeps_airport`, the hidden test command over the two commands (`build`,
  `estimate`, `post`, `remove`, `clear`, `classic`, and the prints `info`, `tile` and `find`), plus the plane
  actions listed in airports-planes.md.

## The airport

- `AT_MODULAR` (253) is the airport type, `AirportSpec::modular` its spec: the dummy state machine, no depots, size 0,
  noise 4, catchment 5, upkeep factor 20. `Airport::IsModular()` tests it. A station holds a classic airport or a
  modular one, never both (`STR_ERROR_AIRPORT_STATION_HAS_CLASSIC`).
- `st->airport` is the bounding box of every piece, at most 64 tiles a side, since the save keeps `w` and `h` in a
  byte each. A loop over it checks `TileBelongsToAirport`, as for a NewGRF airport with holes.
- Only terminal tiles sit in `st->rect`, so only they count toward station spread and only they give catchment,
  acceptance and walk zones. `IsAirsidePieceTile` names every other piece, which `Station::RecomputeCatchment`, the
  rect scan, the after-load rect rebuild and the walk flood skip. An airport with no terminal has an empty rect, and
  `UpdateStationSignCoord` then puts its sign on a piece. Every build and removal ends in
  `AfterAirportStationPiecesChanged`, which moves the sign into the rect and the staff's tile onto a tile left.
- The sign is drawn elsewhere than `st->xy`, which stays game state: `Station::UpdateVirtCoord` places it from the
  pieces' sprite boxes (`ModularAirportSignPoint`), centred on the terminals, else the airside, just below or above
  the pieces under it, whichever is nearer. Only clients draw it, and every piece build or removal and every load
  calls `UpdateVirtCoord`, so it follows the pieces and a joining client gets the same place. While `st->xy` is off
  the airport, as after Move sign or on a joined stop, the sign stays on that tile.
- Stands, hangars and fuel farms skip the spread check too, by design: a stand may sit far from a joined bus stop, and
  only the 64 tile box bounds it.
- Noise is heard from the runway ends (`ModularAirportGetNearestTown`), the first piece standing in while there is no
  runway. A lookup per piece froze the game when a big airport was bulldozed tile by tile.
- `CmdBuildAirport` refuses to put a classic airport over a modular piece, since its upgrade clears the old
  airport's whole area.
- One airport, one height: the first piece sets it (`GetTileMaxZ` of the drag's first tile) and every later drag
  levels its tiles' corners to it with `TerraformLand`.
- Company jobs count a modular airport's posts through `CountAirportPosts`: 4 a stand, the tower and fire crew with
  the first terminal and 1 controller for each full-length runway past the first ([peeps-company-jobs.md](peeps-company-jobs.md)
  Stations). Hangars, taxiways and fuel farms employ nobody.
- Planes: the spec has no depots and a dummy machine, so the hangar accessors and every move branch on
  `IsModular()` ([airports-planes.md](airports-planes.md)). A helicopter cannot use a modular airport.

## Map bits

A piece is an Airport station tile with `m5 = APT_APRON`. `m8` holds the piece (also in the worktree's
`docs/landscape.html`):

| Bits | Meaning |
|---|---|
| 0 | Set on a modular airport piece |
| 3..1 | Kind: 0 runway, 1 taxiway, 2 terminal, 3 stand, 4 hangar, 5 fuel farm |
| 5..4 | Direction as a `DiagDirection`: the runway's axis (SW for X, SE for Y, as `AxisToDiagDir` gives), a stand's nose, a hangar's or fuel farm's door, the side of a terminal its stands are on |
| 6 | A plane holds the piece ([airports-planes.md](airports-planes.md) Holds) |
| 7 | Runway: the last plane given it landed ([airports-atc.md](airports-atc.md)) |
| 8, 10..9 | Diagonal piece and its track ([airports-diagonal.md](airports-diagonal.md)) |
| 11 | Runway crossing: a straight runway piece both axes' runways run through ([airports-atc.md](airports-atc.md) Runway crossings) |

## Cached lists

- `Airport::modular` (`ModularAirportPieces`): `runways` (each run as start tile, axis and length), `terminals`,
  `stands`, `hangars`, `fuel_farms`, all in tile index order, `usable` (a plane can land, reach a stand and
  leave) and `hangar_joined` (a landing plane can also reach a hangar's door, what `Airport::HasHangar` answers).
  Never saved.
- `RebuildModularAirportPieces(st)` fills them from the map after every build and removal (through
  `RefreshModularAirportPieces`, which also drops depot orders to a hangar that stopped being joined), and
  `AfterLoadModularAirports` after a load, called from `InitializeWindowsAndCaches` before `UpdateAirportsNoise`.
- A runway run is a straight row of runway tiles of one station on one axis. Two runs side by side are two runways.

## Commands

- `Commands::BuildAirportPieces` (end tile, start tile, kind, direction, station to join, adjacent): one drag along X
  or Y. A terminal also builds the stand in front of each tile, on the side its direction names. Hangar and fuel farm
  take one tile. `DiagDirection::Invalid` lets the game pick: a stand noses to a terminal beside it, else away from a
  taxiway, and a door faces the nearest taxiway within 8 tiles. A terminal needs its side given, which the toolbar and
  the console take from `PickTerminalStandSide` (a taxiway within 8 tiles past the stand row, else a runway).
- It is `CMD_NO_TEST`, since levelling changes what the checks see. The run levels first, and when the land then
  refuses to level or clear it charges the levelling done and builds nothing. The estimate prices each corner
  against the untouched land, as Level land does: it reads high where corners share tiles to clear (a 3 tile slope
  showed 10452 and cost 5547), and low on a deep cut, since every step of a corner is priced as its first. So the run
  refuses up front only below the least the drag can cost (the pieces plus the bare terraform price of each step). Past
  that it prices each step again before it takes it, and when the money runs out it charges the levelling done itself
  and fails with the not enough cash error.
- `Command::Do` checks the money against the estimate before it runs, so a script or the console's `build` is refused
  where the toolbar, which posts the command, is not. The console's `post` takes the toolbar's path.
- Tiles that already hold the dragged kind are skipped, a runway over a taxiway replaces it, a taxiway over a runway
  is skipped, a straight runway over one of the other axis makes a crossing, and any other overlap is refused
  (`STR_ERROR_AIRPORT_PIECE_IN_THE_WAY`).
- A piece beside a station joins it, and one that links two airports makes them one
  ([airports-joining.md](airports-joining.md)). Ctrl opens the join pick. A piece that touches no station starts a
  new one. The council checks (noise, or two airports a town) run for an airport's first piece only, so a stray
  hangar two tiles off counts toward the town's two until a piece links it.
- `Commands::RemoveAirportPieces` (end tile, start tile, kind): removes the company's pieces of that kind in the
  area. A terminal's stands stay as stands. Demolishing a tile removes its one piece through `ClearTile_Station`.
  The last piece takes the airport off the station.

## Toolbar

- `BuildAirToolbarWindow` holds Runway, Taxiway, Terminal, Stand, Hangar and Fuel farm (hotkeys 1 to 6), the classic
  airport picker (7, kept until the plan's step 6), Demolish (8) and Remove (R), which turns the piece buttons into
  removers as the rail bar's toggle does. F flips a dragged terminal's stand side.
- The flip is a hotkey with no widget. Its number sits past the last widget, since a negative hotkey number is never
  dispatched.
- A terminal drag widens `_thd.selend` by the stand row, and `OnPlaceMouseUp` takes that row off again before the
  command. The coverage view and the cursor's walk preview show while Terminal or Stand builds.
- A held build drag shows its pieces faded inside the tile borders
  ([ui/road-drag-ghost.md](ui/road-drag-ghost.md) Airport drags).

## Look

- `GetAirportPieceLayout` picks each piece's ground and building by kind, direction and neighbours: runway asphalt,
  the land's ground under a taxiway's paved strip, apron concrete under the rest, a jet bridge on a stand whose nose
  touches a terminal.
- The art, the taxiway strip, the paint, the windsock, night lights and the toolbar's build marks:
  [airports-look.md](airports-look.md).
