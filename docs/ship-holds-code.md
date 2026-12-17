# Ship holds code

Ships with several holds, such as the push convoys of 2 and 4 lighters ([river barges](design/river-barges.md)).
Read before changing `src/ship_holds.cpp`, a ship path that walks a ship's parts, or a ship's refit.

## The badge

- A ship engine whose set gives it the badge `peeps_ship_holds/<n>` is built with n holds. NML 0.9.0 cannot set the
  articulated callback for a ship, so the badge stands in for it.
- `BuildShipHolds` (`ship_holds.cpp`) runs at the end of every NewGRF load, after `BuildShipDrafts`. It reads the badge
  of each ship engine, keeps n between 2 and `MAX_SHIP_HOLDS` (8) and sets `VehicleCallbackMask::ArticEngine` on that
  engine, since every check for parts reads that bit. A badge of 1, 0 or a figure that does not parse is ignored.
- `GetNextArticulatedPart` answers for such a ship before it asks the set: parts 1 to n-1 are the front's own engine.
  So each hold has the engine's capacity and refit list, and the set's `GFTOF_MULTI_PART_SHIPS` test is not needed.
- `ShipEngineHolds` gives n, or 0 for an ordinary ship. The table is rebuilt from the badges on each load and is
  never saved.

## Parts

- The parts are ordinary hidden articulated parts (`AddArticulatedParts`). Only the front ticks, moves and finds its
  path. Selling, autoreplace and a line's Replace fleet take the whole chain, as for any multi-part vehicle.
- After `AddArticulatedParts`, `CmdBuildShip` runs the capacity callback for each part, which got only its engine's
  capacity property, then `UpdateCache`, which sets each part's cargo age period. Before the parts, `check_caches`
  found the parts' period stale.
- Running cost and company fuel read the front engine only ([peeps-fuel.md](peeps-fuel.md)), so a convoy pays and
  burns once. Its crew need sums every part's capacity ([peeps-drivers.md](peeps-drivers.md)).
- A ship's length on the quay is the set's length (`ShipLengthTiles`), not its part count. A push convoy is 3 tiles,
  so it takes only a run of 3 tiles or more ([ports-code.md](ports-code.md) The wait).
- The draft and the load cap (`ShipDepthNeed`, `ShipAboard`, `KeepShipUnderLoadCap`,
  [water-depth-code.md](water-depth-code.md)) walk every part and count mass, never units. A hold of coal counts whole
  tonnes and a hold of grain tenths, so a sum of units would read a convoy with full coal and empty grain as 9% loaded.
  Room under a cap goes back to each hold's units (`ShipLoadRoom`, `ShipHoldUnitsOver`).
- Each hold refits on its own: a refit command on a part's id with one vehicle refits that hold while the others keep
  their cargo. A refit of the front with no count refits every hold, as the AI's `RefitVehicle` does.
- Code that lists ships iterates `Ship::IterateFrontOnly`, so a convoy counts once.

## Save

- Nothing new is saved. The parts load as any articulated vehicle's. A save whose engine has lost its badge keeps
  the parts it was built with until the ship is replaced.

## Tests

- `tools/shipdepth/convoys.sh <dir>` builds the shipset with `convoy_set.py`, which adds the badge to the Pegwell
  hovercraft (3) and the Europa barge (1) for the break cases. The ShipDepth AI (scene 2) buys both convoys, the two
  badged ships, a convoy sent loaded to its depot and one autoreplaced by a 4-lighter. They run from a river mouth
  quay to an inland quay. The month 3 save reloads.
- The scene refits convoy_2's second hold to grain with `peeps_shipdepth refit <vehicle> <hold> <label>` and the
  depot convoy's second hold to sand while the first holds coal. `peeps_shipdepth` prints each ship's holds and a
  count of ship vehicles against holds, which must be equal.
- `convoys_check.py <dir>` fails unless each hold loads and unloads its own cargo, the need follows the mean fill of
  the holds, convoy_2 is listed part full with coal and grain, convoys moor only on runs of 3 tiles and never on the
  2-tile quay, the depot convoy refits one hold and sells whole, the swap is a whole 4-lighter, the hovercraft has 3
  holds, the Europa barge 1, and the reload lists every hold as saved.
