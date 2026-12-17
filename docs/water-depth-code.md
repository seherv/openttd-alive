# Water depth code

The code behind step 5a of [design/water-depth.md](design/water-depth.md). Read before changing a water tile's
depth, a site that makes new water, or the depth pass.
Dredging, which deepens dragged water at once through `ChangeWaterDepth`, has its own page,
[water-dredging-code.md](water-dredging-code.md).

## Storage

- `src/water_depth.h` holds `GetWaterDepth(tile)` and `SetWaterDepth(tile, decimetres)`, one byte a tile in
  decimetres in `_water_depth`, beside the map and not in its tile bits. A dock, quay, buoy, lock or platform built on
  water keeps the depth under it, and the water left when it goes reads the same.
- 255 (`WATER_DEPTH_MAX`) is 25.5 m and deeper. `AllocateMap` fills the array with it, so a map with no depths reads
  full depth everywhere.
- A depth means something only where `HasTileWaterGround` holds. Land tiles keep whatever their last water had.

## Save chunk

- `WDEP` (`sl/water_depth_sl.cpp`) writes the array whole, one byte a tile. A save without it keeps every tile at 255 from the map's allocation, so its ships sail
  as before. `WDEP` sits in the peeps feature's chunk list, so stock JGR skips it.
- A joining client gets the depths through the save, and nothing rebuilds them, so they stay in sync.

## The pass

- `worldgen::ShapeWaterDepth` (`src/worldgen/depth.cpp`) runs at the end of `GenerateLandscape`, once the sea and the
  rivers exist and before towns and industries. It reads the tiles, so it runs for every generator and the scenario
  editor's random land. Above 4096 x 4096 it logs a line and leaves all water at 255, as the land pass skips.
- It ports `tools/worldgen/depth_model.py`. The map's void edge tiles take the tile inside them. An exact distance
  transform (Felzenszwalb) gives each water tile its distance to land and its nearest coast tile. The pass works out
  that coast tile's shelf width once, from three things: the share of water within 8 tiles of it, the highest land in
  the 17 by 17 tiles round it, and slow noise along the coast.
- The noise starts as random values from the game's random, one every 4 tiles for the coast noise and one every 2
  for the ripple and the sand banks. A box blur smooths them, each tile reads them bilinearly, and they are scaled to
  a spread of 1.
- A river tile in no 2x2 block of water is a stream (2 m). Other water above sea level is 3.5 m.
- At sea level, the pass finds rivers by shape, as the prototype does. A water tile runs river depth when no water
  within 10 tiles of it lies more than 3.5 tiles from land, so a narrow strait counts as a river. It runs at least
  river depth when no water within 3 tiles lies more than 2.5 tiles from land, which catches a river's last tiles
  by the sea, and on any river class tile. River depth is 8 m within 24 tiles of open sea (water 6 or more tiles
  from land, not river, at sea level), else 4.5 m.
- Each mouth (river tiles within 2 tiles of other water, grouped) runs a Dijkstra over water in a 97 tile window
  to the nearest non-river water as deep as the river, and deepens the path and its 4 neighbours to that.
- It takes about 80 ms on a 1024 map and 1.1 s on 4096, with a peak of 11 bytes a tile (200 MB on 4096) during the
  first distance transform.
- The run log's `Water depth:` line gives the mouths, carved tiles and time.

## New water

Each site sets the depth only where the tile had no water ground before its clear, so rebuilding over water, or over
an object standing in it, keeps what was there.

- Land flooded at sea level, and a shore object the flood takes: 2 m (`DoFloodTile`, `water_cmd.cpp`).
- The water tool (`CmdBuildCanal`): a canal 4 m, a river 4.5 m, sea at height 0 2 m.
- A lock: its parts dug from land 4 m, a middle on a river slope keeps the river's depth (`DoBuildLock`).
- The edge tiles that turn to sea when freeform edges go off take the water inside them, or 2 m beside land
  (`UpdateFreeformEdges`).
- Generation's own water (`ConvertGroundTilesIntoWaterTiles`, the river generators) gets its depth from the pass.

## Depth view

- While the dock, quay, pier or ship depot tool is in hand, every water tile draws as a chart (`src/depth_view.cpp`).
  `DepthViewWanted` (`dock_gui.cpp`) says which tools want it, and a later tool joins there. `UpdateDepthView`, called
  from `SetObjectToPlace` and the dock toolbar's clicks, sets `_depth_view` and redraws the screen when it changes.
- `DrawWaterClassGround` and `DrawShoreTile` return early into the chart while `_depth_view` holds, so the everyday
  water look stays apart. A shore takes the band of its shallowest water neighbour, as a coast tile has no depth.
  Locks, half-tile water under rails and the infinite water edge take a band too. Canal dikes and river edges are not
  drawn in the chart.
- Bands: flats under 3 m, shallow 3 to 7, medium 7 to 12, deep 12 and more (`GetDepthBand`). Each is a recolour sprite
  that turns every water index into one flat shade, so it works in 8bpp and every blitter. No band takes a grey, which
  reads as paving on a river. A dark line runs on the shallower side of a band change, the coverage edge sprites
  recoloured to their inner row.
- Soundings show whole metres on flat open water, every third tile each way at normal zoom and closer, every sixth at
  2x out, every twelfth at 4x out, none farther. Dark figures sit on flats and shallow, light ones on medium and
  deep. They are ground sprites, so the tool highlight, the catchment and ships draw over them.
- `tools/depth_chart/depth_chart.py` writes `depth_chart.grf` (band recolours, the edge recolour, the soundings),
  loaded at `SPR_DEPTH_CHART_BASE`. Rerun it after changing a band colour or the figure font, and
  copy its printed smallmap indices into `DEPTH_BAND_COLOURS`.
- The smallmap's Depth mode (buoy button) shows the four bands in their palette colours (`DEPTH_BAND_COLOURS`) and land
  as in Contours, dimmed.

## Look

- Water shows its depth by brightness running smooth across each tile, look B in
  [design/water-depth.md](design/water-depth.md) Round 1 (`src/water_depth_look.cpp`). Each corner of a tile takes the
  mean depth of the water ground tiles round it, so neighbours agree on a shared corner and no join shows. Land and
  coast tiles have no depth and stay out of the mean. A corner with no water ground round it reads the 4 x 4 ring, then
  2 m.
- Each water pixel reads its depth bilinearly from the 4 corners and a brightness from a table: 166 at 1.5 m and
  shallower down to 104 at 22 m and deeper on a log scale, and 128 is neutral (`WaterShadeBrightnessTable`).
- `DrawWaterGroundSprite` adds the tile sprite with its corners and a kind: all water (the stock flat water) or shore
  (shore sprites, slopes, NewGRF canal and river sprites), which lights only the animated water colours 245 to 254. On a
  foundation it draws plain. A sloped sprite other than a shore, as a river slope or a lock's middle, takes its corners'
  mean, since the pixel mapping assumes a flat sprite. Sea, canal, river, lock, shore and the rail half tile water call
  it, and through `DrawWaterClassGround` so do docks, buoys, depots and industries, objects and airport tiles on water.
  The infinite water past the map's edge takes the edge's corners.
- The 32bpp optimized, 32bpp anim, 32bpp SSE2 anim and 40bpp anim blitters draw the gradient (`DrawsWaterShade`,
  `blitter/water_shade.hpp`). `GfxBlitter` hands them the first pixel's tile position and its steps per pixel and row in
  `WaterShadeParams`, so the sprite draws once, with one brightness when all 4 corners agree. The anim blitters keep
  each pixel's lit brightness in the anim buffer, so palette animation keeps the shade. The 32bpp SSE4 anim and the non
  anim SSE blitters light a whole all water sprite by its corners' mean and leave shore sprites plain. 8bpp shows plain
  water.
- The tidal flats' sand draws after the water ground and before canal and river edges, on flat water tiles with a
  corner under 2 m (`WATER_SAND_DEPTH`), shallower than the 3 m flats band ships and the depth view use.
  `WaterSandMask` sets the corner mask and `WaterFlatsSprite` picks that mask's sprite in `variant_of`'s variant from
  `water_flats.grf` at `SPR_WATER_FLATS_BASE` ([sets-water.md](sets-water.md)). None draw past the map's edge. Streams
  and flooded land sit at exactly 2 m, so they stay clear away from shallower water, where their corners average under
  2 m.
- On seeds 11 and 23, sand draws on 1.8 and 2.4% of flat water and shore tiles against 5.6 and 6.9% at 3 m.
  `peeps_depth` prints both.
- On a shore tile the flats draw only over the water pixels already drawn (`DrawSpriteOverWaterViewport`): the anim
  blitters tell water by the colour in the anim buffer. A blitter without an anim buffer leaves the shore without flats.
  The 32bpp optimized blitter has none, and a whole map screenshot draws through it. At a zoom where Disable water
  animation is on, the encoder turns water pixels into plain colours, so shores there stay plain and get no flats.
- Water appearing, going or changing depth redraws the 5 x 5 tiles whose corners read it (`MarkWaterCornersDirty`, from
  `ChangeWaterDepth` and `DoClearSquare`).
- `peeps_depth bench <n>` times n whole screen redraws with the shading and without, and a palette animation step, once
  the console is closed. On seed 11's coast at 1920 x 1200 in 32bpp SSE2 anim, a redraw took 1.8 against 1.6 ms shaded
  and plain at 2x in and at normal zoom, and 25.3 against 24.6 ms at the farthest zoom. Palette animation stays within
  0.1 ms.
- With the depth view on, its band colours draw in place of the shading and the flats.

## Readouts and tests

- The land info window shows "Depth: 8.5 m" on any tile with water ground, "25.5 m or more" at 255.
- `peeps_depth` prints the band shares and the three coast reach shares, as the prototype prints them, and
  `peeps_depth <x> <y>` one tile's depth.

## Ships

Step 5b, both parts.

- Drafts: the ship set gives `peeps_ship_draft/loaded/<dm>` and `peeps_ship_draft/empty/<dm>` badges (`DRAFTS` in
  `shipset/tools/ships.py`). `BuildShipDrafts` (`src/ship_depth.cpp`) reads them after `BuildShipLengths`. One figure
  serves both. A ship with neither, the hovercraft, sails anywhere.
- Need: the draft at the ship's load (cargo over capacity, summed over its parts) plus 0.5 m, rounded up to the next
  0.5 m, at most 25 m (`ShipDepthNeed`). A tile passes when `ShipTileDepth` reaches the need. A lock or aqueduct reads
  full depth, so the water on both sides decides. A coast tile reads its shallowest water neighbour.
- Where it checks: `CFollowTrackWater` built with a ship refuses a tile too shallow, which covers ship YAPF, the lost
  wander, reversing and leaving a depot. `GetAvailShipTracks` checks the tile a moving ship enters. Berth stretches take
  only tiles deep enough (`StretchesFor`), and runs and free gaps count by their deep parts (`DeepPartsOf`). The glide a
  tile out along a quay (`OpenWaterAlong`) and the drift out to the next row (`ShipQuaySide`) check each tile. Docks and
  buoys count through the region path, whose origins are the patches at the ship's need.
- Water regions: each keeps its plain labels and, for each depth step that splits its water differently from the step
  before, one more labelling (`UpdateDepthLabels`, from the in-region links the plain flood followed). The steps are the
  needs just above each depth in the region. A region whose shallowest water passes the need answers from its plain
  labels. A tile too shallow gets no patch. A neighbour search masks the edge bits by the edge tiles' depth. Patches
  carry `need`, compared but not hashed, so one search runs at one need. Regions come from the map and the depth array
  only, so a joining client builds the same. `check_caches` compares the depth labellings too.
- `ChangeWaterDepth` writes a depth in play and invalidates its region. The pass invalidates every region at its end.
- Start: a ship on a tile too shallow for it now, as after loading at a shallow quay, starts from the patches of the
  tiles round it that it can enter (`ShipStartPatches`). With none, or with no tile to sail on to from a deep spot
  (`ShipStranded`), it is lost. In a depot it stays in, and afloat it turns back and forth on its tile without a search.
- Lost: no path at the ship's need gives the engine's lost flag and news. A ship that cannot reach its next stop even
  empty stays lost.
- Load cap: `BeginLoading` calls `UpdateShipLoadCap` once per stop, after `PrepareUnload` staged the cargo.
  `ShipLoadCapNeed` walks each way the ship can sail to its next station that unloads (`NextWays`): buoys, depots and
  stops that unload nothing are legs, since cargo stays aboard. A stop unloads nothing for a part whose order says no
  unload, or whose cargo the station does not accept on an order that forces neither unload nor transfer
  (`UnloadsNothingAt`), so a milk run caps at its first quay. Where cargo destinations route cargo to a transfer at such
  a stop, the ship loads less than the water allows. A stop where any carrying part unloads ends the way for all of
  them. A way that has read every order without finding one ends at its next stop, unloading or not. A condition or a
  depot for service only if needed splits the way, a nearest-depot order is left out, and a way follows at most 64
  jumps, as the game does, with at most 8 ways. A station's leg ends on its berth tiles (`IsShipBerthTile`), or on any
  docking tile when none is reached. Per leg, where the full draft finds no region path but the empty one does, it
  binary-searches the 0.5 m steps for the deepest need that does (`YapfShipReachesAtNeed`), from the last leg's end. The
  shallowest leg and way cap. It saves that need in `Ship::load_cap_need` (0 uncapped). A stop where
  no part loads by its order and nothing stays aboard clears it, and the order rather than the current one decides,
  since a line shuts and opens the doors through the current order. An order edit reaching a loading ship
  (`InvalidateVehicleOrder`, `InvalidateVehicleOrderOnMove`, so each sharing ship and line row edits too) sets
  `Ship::load_cap_stale` (saved at 113), and so does freight an intake turns away while it unloads (`KeepUndelivered`).
  The load follows from the need and the capacity at the time (`ShipLoadAtNeed`), so a refit at the stop changes the
  load, not the cap. The need and the cap count mass (`ShipHoldMass`, 1/160 t), so holds in whole units and in tenths
  add up ([ship-holds-code.md](ship-holds-code.md)). `ShipLoadRoom(hold)` is that load less the mass kept and reserved
  over all the parts, in the hold's own units. In
  `economy.cpp` it bounds reservations (`ReservableCapacity`) and each part's `cap_left`, freight kept aboard returns
  any part's reservations past the cap (`ReturnPastShipLoadCap`), and a capped ship with no room left counts as full, so
  a full load order leaves. The details window shows "Loaded to 60%, 8 m on the way" while capped (`ShipLoadCapText`).
- Over the cap: the cap holds for all cargo aboard, not only the load. `KeepShipUnderLoadCap` runs at the top of each
  `LoadUnloadVehicle` call and in `HandleLoading` before the ship leaves. It works a stale cap out again and returns
  reservations past it. Cargo still past the cap that the ship loaded at this stop goes back as reserved cargo does
  (`VehicleCargoList::ReturnKept`), unpaid, and its riders wait on as returned riders. The rest, kept from earlier
  stops, is staged for transfer (`VehicleCargoList::TransferKept`), the last kept units first. This covers cargo kept
  past a stop that does not take it, cargo routed on past a stop that does, the other parts where one part unloads, and
  an order edit after loading. Each packet gets its next hop the way `Stage` gives one, and a new route when that link
  is restricted, so cargo destinations route it on, and the transfer credit shows above the ship. At a stop that unloads
  nothing, a ship still unloads that transfer. Peep packets get off as at any transfer (`OnPeepCargoWaiting`) and wait
  for their next hop, or for the sweep with none. A passenger part ends the way at any station, since riders get off
  where they are not taken.
- Station window: a station with a dock shows "Berth draft: up to X m", the deepest water over its berth tiles floored
  to a step less the 0.5 m keel (`StationBerthDraft`), "any" when a berth is a lock or aqueduct, 0.0 m on water under
  1 m.
- Placement: `CheckIndustryWaterDepth` (`industry_cmd.cpp`) keeps sand banks and fishing grounds on water 7 m deep or
  more, platforms on 12 m or more and fish farms on 7 to 12 m (`WaterDepthsOf`), at world generation and in play, and
  the refusal names the depth found. Only the water a layout builds on counts, not coast and not the water it keeps
  clear. Scenario editor placement with restrictions off skips the check, but random placement still draws only such
  water. `PlaceIndustry` draws a sea industry's tiles until one stands on such water (`DrawIndustryTile`), else most of
  its tries fail on the wrong depth. At world generation `SeaWaterScope` reads once per rule whether the map has any,
  and a call gets 256 draws a try. In play a call gets 16,384 draws in all.
- Fish farms fit on too few spots for random draws. `PlaceFishFarm` lists every spot within 40 tiles of a town with
  the right depth under the pens and a lane deep enough for the workboat (`FishFarmSpots`), and tries them in random
  order. World generation keeps one list for all farms, play looks near 16 random towns. Keep `FISH_FARM_TOWN_REACH`
  the same as the distance in `industryset/src/fish_farm.pnml`. Seeds 1, 7 and 11 get 7, 10 and 10 farms.
- Seeds 11 and 23 with the maps.sh settings, before depth, then the 7 to 12 m band, then the floor: fishing grounds 26
  and 27, then 15 and 18, then 21 and 26 at 8.8 to 25.5 m, sand banks 26 and 28, then 16 and 20, then 22 and 27 at
  8.3 to 25.5 m, platforms 21 and 21, then 17 and 22, then 18 and 21 from 14.5 m. One industry of a type per town
  bounds seed 11: open sea lies near few towns. With several per town both seeds place all they want. Seed 11's port moved from 4.5 m coast to 8 m, seed 23's had 8 m. Placing every industry took 161 and
  158 ms, 189 and 174 ms with the band's map scan per call.
- Port city: at world generation `FoundPlannedTowns` first tries only port sites whose water within 6 tiles has medium
  water within 3 tiles of land or coast (`CoastDepthNear`), then the rest when none of those founds a city.
- New water keeps fresh depth: every site that makes water in play goes through `ChangeWaterDepth` or a depth write of
  its own (New water above), and industries and objects on water leave the depth array alone, so their tiles keep their
  depth when cleared. Part 2 found no site to fix.
- Water bodies (`ship_berth.cpp`) are keyed by need. Port boats search for a depot at the deeper need of pilot and tug,
  crew boats and workboats at their own. The escort glide to `PlaceBy` skips the check, since it stays beside a ship
  that needs more water.
- Cost, seed 11 with the maps.sh settings: on 1024, 362 of 1707 water regions keep 680 extra labellings, 186 KB, and
  a full rebuild of every region takes 70 to 140 ms. On 4096, 3006 of 17347 keep 5877, 1.6 MB, 640 ms. A profile puts
  the depth labelling at about a third on top of the plain flood. Regions rebuild one at a time as they change. With 46
  ships on the sea scene a ship path search takes 40 to 60 us.
- Test: `tools/shipdepth/run.sh` carves a sand bank, a shoal inlet and a shallow quay on the ship pace sea map with
  `peeps_shipdepth set`, and `check.py` checks which way each ship sailed and which got lost. The cap cases load a
  Marstein at a 9 m quay behind 7 m water, with a dock, a depot, a refit to steel or a condition that jumps past a
  shoal stop next, and a deep ship whose next stop is out of reach even empty. Ships from 20 m quays pass a stop that
  unloads nothing, a buoy, an order put in while loading, a milk run through a stop that does not take their wood
  (`cap_milk`), and the 9 m quay put in when full, at the quay (`cap_over`, which gives the excess back) or at a stop
  that unloads nothing (`cap_kept`, which leaves it there as a transfer). A lock on a terrace (`depth_map.py`) lifts
  a ferry to a canal a deep ship cannot reach.
  `peeps_shipdepth industries` and `port` read the sea industries' depths and the port's coast depth.
  `regions.sh` measures the region labellings on a generated map.
