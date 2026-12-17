# Coverage view (2026-11-10)

What the player's stops reach, on every building of the map at once. Decided with the user on 2026-11-10, from the wish
to see city coverage at a glance, the way Rollercoaster Tycoon switches views when a path tool is picked.

## Decisions

- When it shows (user, 1A): any stop tool shows it while the tool's picker is open, and the K key pins it on until K is
  pressed again. Laying plain road does not show it. The town window's Coverage button is the same pin, so it stays
  lowered through any other action and after the window closes.
- What it paints (user, 2B, quieter look 2026-11-13): a house no walk zone of the company reaches is red, and a house
  one reaches is left plain. The company's own stations are white. Only the local company's stops count.
- Stores and industries show both needs on the building (user): left plain with a freight stop and a passenger stop,
  red with neither, orange with no freight stop, purple with no passenger stop.
- Colours mark reachability only (user). A store stands on a town road among houses, so its customers walk to it and it
  never turns purple or red. A store is plain with a freight stop and orange without.
- The tool held decides the reach drawn on the ground: a bus or tram stop draws the walk zones in blue, a truck stop
  draws the freight stops' 1-tile industry reach in green dots and their mail squares as one dashed white outline, and a
  rail station, dock or airport draws both ([freight-reach-views.md](freight-reach-views.md)).
- The pin needs a company to show stops of. A spectator and the scenario editor get a disabled Coverage button, and K
  does nothing there.
- Replaced: the town window's Coverage button used to tint one town's houses and shared one highlight slot with every
  station tool, so picking a tool or hovering a station cleared it. That per-town highlight is gone.

## Quieter look (2026-11-13)

The first look outlined every tile and every served building in cyan, so walk zones became a mesh over the town and
drowned the buildings, worst at night. Decided with the user on 2026-11-13.

- Ground reach is a sparse dot wash (user), 1 pixel in 4 on a lattice along the tile edges, with no tile lines.
- Only problems are marked on buildings (user), so the few red, orange and purple shapes stand out.
- A problem or stop is one outline around its whole shape (user), not one per tile. Touching tiles of one tint share it.
- The station highlights (a station window's zone, the station a new stop would join) follow suit, one outline per
  shape, since they brought the per-tile mesh back in the commonest build, extending a station.
- At night the marks sit under the buildings in front and darken with the map (user), where they used to skip the
  grade and draw over everything. The cursor, drag boxes, a stop's build preview and the station highlights still draw
  over the graded map.
- The pickers' "Coverage area highlight" Off hides what a stop tool adds (user): building marks, ground wash and the
  build preview. It defaults to On, since stock's Off would hide the view from a new player. A K pin still shows the
  building marks with Off, since K is an explicit ask.

## Rules in the code

- `src/coverage_view.cpp` decides a tile's tint, and `DrawCoverageViewMark` in `viewport.cpp` draws it. It is drawn on
  the local client alone and no game state reads it. Another highlight on the tile (a station window's zone, the shown
  walk zone) replaces the tint.
- The marks are `coverage_marks.grf` from `tools/coverage_marks/coverage_marks.py`: a dot wash and 4 edge lines per
  slope, in greys 10 and 13, which the selection and zoning recolours both map (the zoning ones drop 9). Zoom-out levels
  have their own sprites, since the engine's halving turns the dot lattice into stripes. A half tile foundation takes
  its lower part's mark, and a station highlight keeps the stock rectangle there.
- A problem or stop tile draws the edge toward each neighbour of another tint or under another highlight. Another tile
  of the same industry shares the tint without a lookup, and a neighbour of a type the tint never takes skips it.
- The marks go through `AddGroundMarkSprite`, in the drawing order, never `DrawSelectionSprite`, whose night path
  collects highlights aside and draws them over the graded map.
- The pickers' highlight buttons go through `SetStationShowCoverage`, which redraws the view. A setting hook would
  not fire, since the pickers write the setting directly.
- A passenger stop reaches a house, store or industry when a walk zone of the company holds one of its tiles
  (`WalkStationsReaching`), the test a peep getting off at the stop walks by, whatever the trip's purpose.
- A freight stop is a station of the company with a rail, truck, dock or airport part (`HasFreightPart`) whose 1-tile
  reach holds a tile of the industry (`StationReachesIndustryTile`, `Industry::stations_near`). An industry that takes and makes no cargo but its crew needs none.
- An industry with a neutral station (an oil rig) is blue, since it serves itself.
- The reach dots and the mail outline come from two bits per map tile, the reach and the squares, rebuilt before a draw after any station's catchment or
  owner changed (`NoteCoverageViewCatchmentChange`, called from `Station::RecomputeCatchment`, the station's destructor
  and a company merger) and when the local company is another one.
- Each stop picker keeps a `CoverageToolHold` and lets go of it in `Close()`. The hold lets go once, since a picker's
  `Close()` runs a second time from the tool it resets.
- A walk zone that changes while the view shows redraws every viewport, since a zone reaching one tile of a house or
  industry changes the tint of all its tiles.
- A stop's build preview draws over the red, orange, purple and green tints, which a new stop could still change, and
  stays off a served building, a stop and a zone. Its look (green dots and line on the reach, the dashed square, the
  hover's outline and tooltip) is in [freight-reach-views.md](freight-reach-views.md).
- `peeps_coverage` drives the pin and the tools from a script, and its `count` times one pass over every map tile with
  the outlines' neighbour checks.

## Open

- JGR's zoning toolbar still has its own "unserved buildings" and "unserved industries" overlays, which go by the
  catchment square. Remove them once the coverage view has been played.
- Mail still travels by the catchment square, shown only as the dashed outline, with no served or unserved tint.
