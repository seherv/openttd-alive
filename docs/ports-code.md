# Ports code

Code reference for berths, quays and piers, ports steps 1 and 2 ([design page](design/ports.md) Build plan). Read before changing
`src/ship_berth.cpp`, a ship's arrival or braking in `ship_cmd.cpp`, the ship pathfinder's destination, or any path
that moves a ship into, out of or past a dock.
A ship with several holds is one ship at a dock ([ship-holds-code.md](ship-holds-code.md)).

## What holds a dock

- A berth is one dock of a station, keyed by the dock's water part tile. A station with several docks has as many
  berths. An oil rig or other industry neutral station is one berth, keyed by `st->xy`.
- `ShipBerthOfTile` maps a docking tile to its berth. A tile beside two docks serves the one it lies in front of
  (the dock's axis), else the lower dock tile, so two ships never share a tile.
- A ship's berth state lives on the ship: `berth_station`, `berth_tile` and `berth_wait`, plus
  `VehicleShipFlag::Anchored`. `berth_station` set with `berth_tile` invalid means it waits. Both set means it holds
  that dock.
- `Station::berth_ships` lists the ships that wait for or hold a berth there. It is not saved. `AfterLoadShipBerths`
  rebuilds it from the ships. Every computation over it ignores its order.
- A ship holds its berth from its claim through `OT_GOTO_STATION` and `OT_LOADING` at that station. `ShipCheckBerth`
  runs each tick before the ship moves and drops the berth once the ship leaves, its order points elsewhere, a
  non-stop order passes the station, the dock is gone or no docking tile serves it any more (`IsBerthOf`), or the ship
  is stopped away from it. A broken-down ship keeps its place. On its look tick a ship sailing for its berth drops it
  once the berth lies off its water, as when a lock on the way is removed, and waits again.
- A holder's `berth_wait` restarts when it moors. A ship moored `BERTH_YIELD_DAYS` (15 days, scaled by day length)
  leaves when another ship waits that could take its berth and reaches no free one (`ShipYieldsBerth`). A full load
  can wait for the very cargo that ship brings, so the ship keeps its order and joins the back of the wait.
- A moored ship whose tile a newly built dock now owns moves its claim to that dock if it is free.
- A moored ship with no berth (its dock rebuilt) takes its tile's berth if it is free,
  else leaves the station.
- A station with nothing a ship can claim on its own water, no dock, no water to moor on and no stretch still held,
  takes it on any docking tile it reaches as before berths, with no wait (`StationHasBerths`). That happens when a
  rival dock is built beside every piece's water, or when the quays lie on a basin the ship cannot reach.
- `~Ship` drops the berth, and `~Station` calls `ForgetShipBerths`, so a sold ship or a removed station leaves
  nothing behind. A company merge or bankruptcy sells or moves the ships through those paths.

## The wait

- A ship whose current order stops at a station claims or joins the wait when it is about to enter a tile within
  `SHIP_ANCHOR_RANGE` (4) Manhattan tiles of the station's docking tiles (`ShipAnchorsBefore`). A ship that reaches
  a docking tile first claims there (`ShipMayMoor`).
- Order: the tick it joined (`berth_wait`), ties to the lower vehicle index. A waiter claims when fewer waiters are
  ahead of it than berths are free (`WaitersAhead`, `TryClaimBerth`), so a later ship never jumps the queue. Both
  counts take only the free berths it can sail to, and the waiters ahead on its water that can sail to one of them.
  On its water means one body of water at any draft (`ShipsShareWater`). Draft is `CanSailToBerth`'s test alone,
  since a loaded waiter cannot reach the shallow docking tile an empty ship lies on, yet both sail to the berth.
- A claim takes the nearest free berth on the ship's water (`CanSailToBerth`), ties to the lower tile, so a sea ship
  never claims a lake dock of the same station. Water bodies label the water region patches a ship can sail between at
  its depth need (`WaterBodyOf`, docs/water-depth-code.md Ships). Each body is flooded once when first asked, and any
  water region change drops every label. A ship weighs every free berth only as it joins and on its look tick. On a
  docking tile (`ShipMayMoor`) it takes that tile's berth only when no ship waits ahead that can sail to it. A claim
  clears the ship's cached path, so the pathfinder sails for that berth's docking tiles only.
- A waiter looks again every `BERTH_LOOK_TICKS` (8) ticks, anchored or not, on a tick set by its index.
- A ship that cannot claim anchors on its own tile if that is open water, neither a docking tile nor within half its
  length of one, rounded up, where its hull would lie over moored ships, and has no other anchored ship. Otherwise it
  sails on. It anchors anyway before entering a tile within 3, where ships stop avoiding each other, but never on a
  docking tile, where it sails on clear of the docks. A first-in-line ship that sees a free berth between its looks
  sails on too, rather than stop dead. It anchors at its next look if it cannot reach that berth. The range counts
  from the docking tiles on the ship's water alone (`IsNearDocks`), however far they lie from the station sign.
  `ShipStaysAtAnchor` holds it at speed 0 and claims once its turn comes. An anchored ship whose tile turns into a
  docking tile, as a dock or pier goes up beside it, weighs anchor and anchors again clear of the docks.
- `ShipStopCap` brakes a ship toward the berth it holds. A ship that will wait (`ShipWouldAnchor`, by the same counts
  as a claim over the berths and gaps on its water) brakes toward the anchorage of those docking tiles instead.
  That braking counts a Manhattan tile as 2/3 of a tile. Within `SHIP_ANCHOR_RANGE + 1` tiles the ship holds crawl
  speed (`SHIP_BRAKE_CRAWL`). A ship with no berth yet brakes only for a dock no other ship holds. A big ship that
  will lie off for its pilot and tugs (`PeepShipBrakesForEscort`) brakes the same way.
- The vehicle window shows "Waiting for a berth at {STATION}" in orange for every waiting ship, sailing or anchored.

## Quays and piers

- Step 2. Pieces are dock tiles (`StationType::Dock`): a quay is gfx `GFX_DOCK_QUAY_BASE` + its water side, a pier
  `GFX_DOCK_PIER_BASE` + its axis (`station_map.h`). A piece on water keeps its water class. A quay on land has none.
  `CmdBuildDockPieces` and `CmdRemoveDockPieces` (`station_cmd.cpp`) take a drag along X or Y and join stations as
  airport pieces do. Demolish removes a piece too (`RemoveDockPiece`), and `AfterDockTilesRemoved` is the tail it
  shares with `RemoveDock`.
- A quay tile has flat open water on its water side and is a shore slope falling to it, flat land level with it, or
  flat water with no water behind (a deck in a stepped coast). A pier tile is flat water, or at its root a slope
  falling along its axis to flat water, and a pier drag must reach water. A drag fails on the first tile that fits
  neither, with the reason.
- A mooring tile is the flat water tile straight off a piece's water side, or off a pier's two sides. It is never a
  corner, a pier's tip, a classic dock's berth tile or a tile beside another station's dock, piece or oil rig, so two
  stations never claim one tile (`IsMooringTile`, `ship_berth.cpp`). Water between two pieces moors on its lower side
  only. The docking tile code marks them (`CheckForDockingTile`, `IsShipDestinationTile`).
- `StationRuns` caches each station's runs of mooring tiles, held or not, for one tick. Any docking tile change drops
  the cache (`InvalidateShipBerthGaps`), a new or loaded game clears it (`ResetShipBerthGaps`), and a run listed twice
  counts once, since `docking_tiles` can hold a tile twice. `FreeGaps` splits the runs round the hulls of moored ships.
- A ship's length is its `peeps_ship_length/<tiles>` badge, 1 without one (`BuildShipLengths` at NewGRF load,
  `ShipLengthTiles`). A stretch is `berth_tile` (its lowest tile), `berth_len` and `berth_side` (the side its piece is
  on). Stretch tiles run SE or SW from `berth_tile`. A dock berth has `berth_len` 0. A ship longer than every run it can
  sail to takes the longest of them whole and overhangs its ends, as a dock takes any ship (`StretchLength`). Only tiles
  deep enough for the ship count toward a run or a stretch. Its hull counts as held water past the ends (`HullAt`), and
  a claim never puts it over a moored ship.
- `TryClaimBerth` tries a free dock first, then a stretch. Of the free runs of mooring tiles (`FreeGaps`) long enough,
  it takes the end nearest the ship by the sum of distances to its first and last tile, ties to the lower tile, then
  side. Waiters claim stretches in strict turn among those that fit one, so a long ship waits while a shorter one
  behind it takes a short gap. A 15-day holder yields when a waiter will fit once its stretch is free.
- A waiter sails only for tiles it may moor on: a free dock's or a run's, never other piece water such as a tile beside
  a rival's dock (`IsShipStopTile`). A stretch holder sails for its stretch tiles. Once on one, `ShipGlidesToMoor`
  (`ship_cmd.cpp`) stops it, moves it 1 px a tick across to its lane `MOOR_GAP` (5) px from the piece and then along to
  the stretch's middle. The ship turns on the spot and starts loading. `ShipMooringTarget` gives that point. A ship of
  `SHIP_SIDEWAYS_TILES` (2) or more starts a tile out, or a tile past an end, once the row to the stretch's middle is
  open water. It turns there to lie along the quay, glides along, then sideways onto its lane, under tow at a quarter
  speed (`SHIP_PUSH_MASK`). A ship that leaves, or loses its stretch mid-glide, drifts back to its track's centre line
  the same way (`ShipGlidesBackToTrack`). A ship of `SHIP_SIDEWAYS_TILES` or more beside a quay or pier drifts on to the
  next row's centre line instead, and turns there, when that row is open water under its whole hull with no piece past
  it (`ShipQuaySide`). On its row's centre line it checks only when it would turn there.
- Ship YAPF adds 4 tiles for a long ship's corner within `ShipHullReach` of a piece (`YAPF_SHIP_QUAY_TURN_PENALTY`,
  `IsNearDockPiece`), so it turns on open water when a detour of up to 4 tiles allows. That only discourages the turn. A
  long ship sailing along a quay's row can still turn beside the quay.
- `UpdateDeltaXY` gives a ship of `SHIP_SIDEWAYS_TILES` or more a sort box along its whole hull, so it sorts as one box
  beside the pieces. A shorter one keeps the stock box. `bounds.offset` keeps each sprite where the stock box put it.
- A removed piece drops each stretch it was under: a loading ship there leaves, a sailing one waits again. A moored
  ship keeps its stretch while its pieces stand, even once a dock built beside makes the water shared (`IsBerthOf`).
- Staff: `CountDocks` counts every two piece tiles as a dock, 1 post a tile.
- `peeps_quay` (`peep_quay_console.cpp`) builds, removes and lists them for tests. `tools/quays/` is the scene.

## Terminals

- Step 3. Terminal pieces are dock tiles on land: gfx `GFX_DOCK_TERMINAL_BASE` + 4 per kind from `DockPiece::Cranes`
  (cranes, silos, tank farm, passenger terminal) + the front, the side toward the quay it serves (`station_map.h`).
  `IsDockPiece` leaves them out, so mooring and docking tile code never sees them. `IsDockTerminal` finds them.
- One stands right behind a quay tile whose water lies on past it, or on land at either end of a pier along its axis, on
  flat or gently sloped land with a levelled foundation (`CheckTerminalTile`). A drag joins the station of the quays
  it stands behind and fails across two stations. Removing the quay leaves the piece standing, serving nothing.
- Load rule (`QuayLoadTicks`, `ship_berth.cpp`, called from `LoadUnloadVehicle` after `RemoteStandLoadTicks`): a ship
  on a quay or pier stretch loads a slice at full speed when pieces for every cargo it carries serve its stretch, else
  at twice the ticks. A piece serves the stretch tiles right in front of its quay tile, and a pier's root piece every
  tile along the pier. Passengers and mail take the passenger terminal, liquids the tank farm, bulk the silos, the rest
  cranes. A classic dock or an oil rig loads as before. The map is read every slice, so nothing is cached.
- A claim prefers a free stretch at full speed for the ship's cargo, then the nearest gap end (`StretchesFor`). Within
  a gap it offers only the gap's ends and the ends of each run of full-speed places, so a quay lined with pieces still
  packs ships to its ends and `ShipWouldAnchor`'s count holds.
- A bridge over a piece needs as many levels as its art is tall (`DOCK_TERMINAL_LEVELS`: cranes 6, silos 5, tanks 2,
  hall 3). One over the two tiles a crane's boom reaches, its quay and the water's edge, needs 6
  (`IsCraneBoomBridgeAboveOK`) on any tile type, since the crane stays when its quay is removed. Building the crane
  or a new bridge checks it too. A piece takes no bridge pillars.
- Staff: each piece adds posts to the station's total (`TERMINAL_PIECE_POSTS`, `peep_station.cpp`): cranes 4, the
  others 2. The station window counts the pieces from the map, so nothing new is saved.
- Look: each piece's art in company colours on port concrete, a quay or pier's deck with walls where it drops to the
  water, and a pier's end face at its tip (`DrawDockTerminal`, `DrawDockPiece`, `station_cmd.cpp`). The art and its
  slots are in [sets-ports.md](sets-ports.md). The toolbar buttons show its icons. A crane facing SE or SW draws
  its boom tip past its tile as a second cut boxed at boom height (`DrawCraneWithBoomTip`), or a tall ship moored
  under the tip sorts in front of it.
- `peeps_quay` builds and removes them as `cranes`, `silos`, `tanks` and `terminal`, and `adjacent` builds a new
  station beside another. The quays scene tests them.

## Pilots and tugs

- `peeps/peep_portboat.cpp` (docs/design/ports.md Build plan step 4). `_peep_world.escorts` holds a big ship's call by
  its vehicle index, from its berth claim until it moors, and `port_boats` each pilot boat or tug out on its run.
- Start: `PeepShipHeldForEscort`, called from `ShipController` once `ShipStaysAtAnchor` lets the ship go, starts an
  escort for a big ship (`ShipLengthTiles` 3 or more) with a claimed berth at a station with quays or piers. It holds
  the ship at speed 0 until all three boats lie at their places, then sets `ready`. A ship whose escort cannot start,
  with no depot in reach on water deep enough for both pilot and tug, no staff or the models missing, gets a record with
  `alone` set and sails as before, and so does one that claimed on its own quay's water. A ship on another quay's water,
  a lock, an aqueduct or a bank sails on and lies off at the next open water.
- Turns: `EscortsOnShift` counts the escorts a station runs at once from its staff share. A big ship waits with no
  record while the station runs its count, or while a big ship that claimed a berth there earlier waits too.
- Under tow: `PeepEscortPace` caps `ShipAccelerate` at tug pace and `PeepShipTurnMask` slows the turn on the spot. The
  boats leave their own pathfinding once alongside and glide to `PlaceBy` each tick, 2 px at most, so they never take a
  berth or a docking tile's slot. They face the ship's heading all the while (`SlideBeside`), since a stock box across
  the hull would overlap the hull's 3 px half beam and could draw over it.
- Places: `PlaceBy` sets the tugs a fifth of the length in from bow and stern, 8 px out from the ship's centre line on
  the side away from the quay. That side is taken across the ship's heading, so the tugs stay outside a hull that still
  sails across the quay's axis. The pilot boat lies astern, 12 px out on that side while the ship holds a quay, clear of
  a ship moored behind. On a corner heading each offset shrinks to 5/7.
- End: a lost berth, a changed order, a deleted ship or boat, a boat with no path out, or a hold past 3 peep hours
  ends the call, as does `MoorShip` calling `OnPeepEscortedShipMoored`. The boats sail home as company vans. Each first
  turns away from its ship (`AwayFromShip` in `SendBoatHome`) when that way is water or a buoy, because drifting back
  to its row's centre line would take it into the moored hull. A boat whose turned sort box would overlap a hull while
  the boat is off that hull's centre line (`TurnReachesOverHull`) first slides out to `TURN_CLEAR_ACROSS` (19 px) from
  its ship's centre line, still facing the ship's heading (leg `Clear`). The hull can be its own ship's or one at that
  ship's station, such as the ship moored astern of the pilot boat. Boats retire where they are when their depot goes
  or no path leads home. `DeleteCompanyPortBoats` removes them with their company.
- The engine logs `[escort] start`, `alone`, `board`, `alongside`, `end`, `boat ... clear`, `boat ... gone`, `hull over`
  (`PeepCheckShipHull`) and `in hull` (`CheckBoatClearOfHulls`) at `misc=3`, which `tools/tugs/check.py` reads.
  `peeps_tugs` lists the records and sets the test escort count.

## Save

- The `VEHS` chunk holds the three ship fields, `berth_len` and `berth_side` (docs/peeps-save.md). The `PEEP` chunk
  holds the escorts and port boats. The anchored flag rides in
  the saved ship flags. `berth_ships` comes back from them in `AfterLoadShipBerths`, called after `AfterLoadPeeps`.
- `check_caches` compares `berth_ships` with the ship fields and logs a berth held twice, a ship listed twice and an
  anchored ship that does not wait.

## Rules for a new path

- Any code that sends a ship to a dock, takes it out of loading or changes its order lets `ShipCheckBerth` settle
  the berth on the next tick. Never write the berth fields directly outside `ship_berth.cpp`.
- A path that finds a ship's stop tiles goes through `IsShipStopTile`, so a ship with a berth sails only for it.
- Drivers still run at the stop: `PeepVehicleWaitsForCrew`, `OnPeepVehicleAtStop` and the crew swap need no berth.
- The engine logs `[berth] wait`, `claim` (with the berth's tile), `leave` (a waiter whose order went elsewhere),
  `free` (a holder letting go), `moor` (a ship alongside its stretch), `yield` and `weigh` (an anchored ship moving off
  a new docking tile) at `misc=3`, which `tools/shippace/check.py` and `tools/quays/check.py` read.
