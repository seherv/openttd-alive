# Freight reach views (2026-12-02)

How the build tool, the coverage view and the station window show a stop's 1-tile industry reach and the industry
it is built for (DESIGN.md Freight reach of a stop, step 2 of its blueprint). Decided with the user on 2026-12-02 from
mockup sheets drawn on game shots of a shopping street and of the T3 fixture (a bay between a funded greenhouse and a
Village Shop).

## Decisions

- Build preview (user, A): green dots and a green line on the 1-tile industry reach, a dashed white line round the
  houses and mail square. It replaces the blue tile mesh over the whole square. Built stops in the coverage view keep
  the dots with no line, so the line marks the new stop. Rejected: dots over the whole square with a line round the
  reach, and the reach alone with no square.
- Hover (user): the industry the stop would be built for gets a white ground line, which moves to the other industry
  as the pointer crosses to its half of the tile. A tooltip by the pointer reads "For X", and a dim second line names
  the others it serves and the cargo left off ("Also serves Village Shop, not vegetables"). When that cargo is all an
  industry trades, the line reads "Greenhouse not served".
- Station window (user, cargo blocks): a "For" dropdown at the top of the cargo panel lists every industry the station
  reaches, with "Also serves" under it. One block per cargo two industries share or one has switched off, with a
  "from" row per supplier and a "to" row per taker, each with its switch, so both sides of a traded cargo read
  together. Rejected: a "from" list beside the "go to" list.

## Picks not asked

- Changing the built-for industry in the window keeps the station's name. The Rename button is there for it.
- Only the built-for industry is outlined. The others it serves sit under the reach dots.
- The coverage view draws the mail squares of all the company's freight stops as one dashed union outline.
- The hover follows the coverage highlight setting, like the rest of the preview, and shows no tooltip during a drag.
- A bus part with no walk zone falls back to the dashed square.
- The hover tooltip is the game's own box, centred, with a wrap width of 400 so a long industry name keeps its line.
  Its dim line is game grey, which takes the game's text shadow.
- The white line sits on the ground like the reach dots, so a building that fills its tile hides it.
- Next to a station the part would join, the station's reach shows as a green line and the part's dots draw over it.
- The For dropdown reads "For X" in one control and shows in both the accepts and the ratings view. Also serves lists
  only industries the stop serves for some cargo, so one switched off for all it trades shows only in its block.

## Code

- Preview: `SetTileSelectCoverage` keeps the part's type and radius in `_thd.coverage_type` and `coverage_rad`, and
  `DrawCoveragePreview` in `viewport.cpp` draws the reach (`StationTypeReachTiles`) and the square through
  `DrawShapeOutline` with one `OutlineLook` per line. The dashed line is `SPR_COVERAGE_DASHES` from
  `tools/coverage_marks/coverage_marks.py`.
- Hover: `NearestReachedIndustryTile` in `station_gui.cpp` picks the industry from the pointer's world point, the same
  tile the build click sends. `UpdateBuildForHover`, called from every picker's coverage update and the airport
  toolbar's tick, sets the outline (`SetBuildForHover`) and the tooltip from `PreviewNewStopTrades`.
- Built stops: `CoverageTint::Reach` and the mail union in `coverage_view.cpp`, `TileHighlightType::Green` for a
  station window's highlight, and the zoning catchment overlay in green on `StationReachesTile`.
- Window: `WID_SV_BUILT_FOR` posts `Commands::SetStationBuiltFor` with a tile of the industry, which changes
  `built_for` alone. The cargo blocks post `SetStationSupplier` or `SetStationTaker` per row.
