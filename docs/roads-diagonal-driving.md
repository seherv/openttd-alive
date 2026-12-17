# Diagonal road driving

Code reference for how road vehicles drive diagonal road pieces, split from [roads-diagonal.md](roads-diagonal.md),
which holds the map bits, commands and drawing. Junction tiles drive as
[roads-diagonal-junctions.md](roads-diagonal-junctions.md) says. Read before changing a road vehicle's path, speed,
queueing or overtaking where it can meet a piece. A lit junction scene holds its vehicles mid-tile on the A and B tiles
round it, before their crosswalks ([road-lights-code.md](road-lights-code.md) Traffic lights): a road vehicle turning
back on A or B, at its far edge, asks the light before the turn when any of it comes back past the line, and brakes to a
red line by the drive table's frames, on a piece as on a straight.

## Track status and driving

- Track status on a piece tile gives the mask's tracks only, never the crossroads a pair's road bits would give.
- A pair (`IsRoadHalfPiecePairTile`) is a dual carriageway: each piece gives only the way on the driver's side, the
  stock `right_turns` set (`LOWER_E`, `LEFT_S`, `UPPER_W`, `RIGHT_N`) or `left_turns`, or on a motorway the way it
  stored ([roads-diagonal-motorway.md](roads-diagonal-motorway.md)). Each carriageway alternates
  between pair tiles and single ones, so a single piece meeting a pair piece carries that carriageway's way on.
  `GetRoadHalfPieceOneWayTrackdirs` gives both, and leaves a piece between two pairs that disagree two-way.
- `IsOneWayRoadTile` counts every carriageway tile, so nothing reverses there on order and overtaking ends by the lane
  check. A pair turns across the median onto the other piece only under its joined cap: `RoadHalfPiecePairTurnsAt`
  holds where the piece meeting the edge ends open and `PairCapIndex` draws a cap, never on a motorway pair
  ([roads-diagonal-motorway.md](roads-diagonal-motorway.md) Refusals). YAPF's `TryReverse` plans the turn
  (`RoadHalfPieceUTurnDir`) and the vehicle takes it (`MayReverseOnOneWayRoadTile`) by that call alone. A depot's back
  or side, a rail line, a stop across the end or cleared ground beyond it leave it open, so vehicles turn there. Any
  road or tram meeting the edge shuts it and draws no cap, so where a vehicle cannot enter that road, such as a one-way
  road coming in or road works, it waits as at a stock one-way dead end. A stub cut beside a junction, capped square at both ends, draws no joined cap
  and turns nobody. A single carriageway piece past the last pair still waits there.
- Map ends are `GetRoadPieceEnds` kinds ([roads-diagonal-ends.md](roads-diagonal-ends.md)). `RoadHalfPieceSpreadAcross`
  gives `IntoStraight` at a flat plain straight across the edge (exactly `ROAD_X` or `ROAD_Y` on the edge's axis, a road type drawn alike, no
  tram or road works, at the piece's edge height, a zebra or a lay-by stop's taper allowed), or `IntoV` at a right-angle piece
  whose other end runs on, at equal edge height.
- A lone piece (`IsLoneRoadHalfPieceTile`, as roads-diagonal-drawing.md defines it) is the stock corner:
  `HalfPieceDriveData` returns nullptr, `IsHalfPieceDrivenTile` leaves it out of the piece drive state, and YAPF
  takes the corner branch. A single piece with one end nothing meets drives as it draws: an open lane and its turn
  back there, as on any run, and its other end by the table ends below. One open at both ends drives the stock corner,
  as it draws, since two caps leave no asphalt to drive.
- Other pieces drive by `HalfPieceTableEnds`, each end's kind through `GetRoadPieceDriveEnd`, the one map from kinds
  to table ends: square on a lone pair, open where the drawing stops the strip short, the fallback on an end that
  neither runs on nor spreads. `HalfPieceLaneKind` reads the lane kind from `_half_piece_lane_kind`.
- An open lane is the run-on lane cut back until its last point lies on the asphalt the open strip draws, so a vehicle
  stops short of the end kerb. Its turn back runs along the cap from that point to the leaving lane's first one, a
  stock dead end's sidestep on the tile. `half_piece_tables.py` fails unless every turn point is on that asphalt. On a
  pair the U-turn crosses on the joined cap of the kind the partner's far end picks, and the check counts its asphalt
  in. It tries every partner lane kind and fails on any uncapped U-turn off the asphalt, except two layouts a player
  builds on purpose, which it counts apart:
- A U-turn at the vehicle's own fallback end (one-way against it, or tram only) walks from the tile edge across the
  median to the partner's lane, over the verge for up to 9 points. No cap draws, since a road meets that end.
- On a Z tile, each carriageway open at the other end, the U-turn walks diagonally across the median, 6 to 7 points off.
  No cap draws, since the two caps lie on opposite edges and one cap line cannot join them.
- A plain straight with a bent half drives `_straight_bent_lanes` and turns back by `_straight_bent_turns`
  (`BentStraightDriveData`). Every step on a straight asks, so `MayHaveStraightBends` first looks for a piece on the
  two tiles along its axis before `GetRoadStraightBends` reads their ends.
- `GetRoadStraightBends` gives, per edge of a plain straight, the track of the piece across whose end spreads into it,
  else `INVALID_TRACK`. `peeps_diagroad ends <x> <y>` prints each piece's end kinds by name (`run_on`,
  `diagonal`, `taper`, `open`, `straight`, `v`, `capped`, `capped_through`, `stock`) and drive ends, a pair tile's `PairCapIndex` (`cap,-1` for none) and the edges it turns at (`turns`, a mask
  by `DiagDirection`), and the bends.
- Drive points come from `tools/roadset/half_piece_tables.py`, which writes `src/table/road_half_piece_lanes.h` from
  `half_piece_curve.py`'s `drive_lane_ends` with each 2-unit hop split: a lane per drive side, piece, way and lane kind
  (`LANE_KINDS`: both run on, the lone pair's square ends, a spread into a straight or a V at either end, a fallback at
  either or both, an open end at either with the other run on, fallback, or spread into a straight or a V), the turn
  back onto the same piece and the U-turn onto a pair's other piece. It also writes each bent straight's lanes from
  `straight_drive_lane`, and `src/table/road_bend_bands.h`, the drawn band of each bent half for the bends sampler.
  Rerun it, never edit the headers. `BuildHalfPieceDriveTables` adds the end markers at compile time, and `HalfPieceTablesValid` asserts every
  point is on the tile, each step moves exactly a unit, the marker fits, and each turn starts beside its arriving lane
  and ends on its leaving lane's first point.
- `RoadDriveData` picks a piece table from the tile's mask and neighbours on every step, never cached on the vehicle. A
  spread lane keeps the run-on lane's point count (`_half_piece_lane_same_frames`), and a bent straight the stock 16, so
  an end that starts or stops spreading swaps tables under a part at the same frame. A fallback lane is up to 2 points
  longer, an open lane shorter. Building or removing a piece (`HalfPieceNeighboursChanged`) re-seats every part on a
  piece up to two edges off, which covers a piece turning lone and a V losing its run, at the frame of its new table
  whose next point is nearest where it stands, so its next step stays a unit (`ReseatRoadVehiclesOnHalfPieces`). So does
  any change to a tile a piece end reads: road build, removal, conversion, tram, one-way, road works, a stop, crossing
  or light, a terraform, a slip's peel
  (`ReseatRoadVehiclesNearMotorwayPeels`). So do a depot, tunnel or bridge built or removed and a bridge head's road
  bits, since an open end reads them. A part a unit or less off a changed edge hops the 2 or 3 units between the old and
  new lane there.
- A lane keeps one lateral, `x+y` on upper and lower pieces and `y-x` on left and right, 3 units off the centreline.
- A reversing trackdir on a single piece runs along the edge ahead from the arriving lane to the leaving one, then
  `RDE_TURNED`. On a pair it is the U-turn, a Bezier between the two lanes' headings kept on the tile, whose marker
  heads onto the other piece's way. That is the turn at an open end and after a reverse order.
- No curve slows a vehicle along a run (`IsHalfPieceRunDriveState`): `GetCurrentMaxSpeed` skips the curve limit and
  `SlowOriginalModelTurn` the original model's loss. A stock corner (a lone piece too), a lone pair, and a piece
  meeting another at a right angle (`RoadHalfPieceTurnsAcross`, the V) brake as a corner does, and so does a turn back.
  A spread end and the straight's bent half do not (`IsBendingOffHalfPiece`). A piece drive state, a bent straight and
  the first frames of a straight tile after a piece skip the mid-tile direction change delay.
- YAPF charges a piece tile a corner's length plus half `road_curve_penalty` for each end that does not run on, so a
  right angle costs a corner and a bend onto a straight road half of one. A lone piece costs the stock corner.
- Articulated followers on a piece take their trackdir from the map in `FollowPreviousRoadVehicle`, the piece that meets
  the edge they enter by, since piece tables are shorter than the front's path, one way or not, as on a stock road. So a
  part can stand two tiles past its follower, and road work refuses the empty tile between them (`RoadVehicleSpansTile`
  in `EnsureNoVehicleOnGround`), where the follower would find no way. Parts on corner-touching tiles have two tiles
  beside both, so only the one whose road meets each part's road across their shared edge is refused, the one driven.
  On another tile the part ahead has already left,
  a follower takes the way it can enter that leads nearest that part (`TrackdirTowardsPartAhead`).
- A turn back on a piece or at a joint, and the lane after it, can take fewer frames than the parts' spacing (up to 8),
  so the part ahead may have left the tile before its follower turns. A follower at a tile edge also turns back when
  the part ahead stands on a tile it entered from the follower's tile other than the one ahead (`PartAheadTurnedBack`),
  and leaves its turn on a piece tile by the way the map gives the front (`TurnedBackWayFromMap`). Only the front asks
  whether it may turn on a one-way tile, so a follower never stalls where its front turned. A part that stalls lets the
  parts ahead move on that tick, so a follower-only refusal splits the vehicle: two remain, a turn whose tile changed
  to offer no way out and `CannotEnter`. The shortest turn plus the lanes after it outlasts the spacing, so the part
  ahead is never two tiles on when its follower reaches the edge.
- Parts bunch on a turn back shorter than their spacing, standing on one point, and each turns in place by its own
  heading, so a later part could reach the turn's end first and then turn back again behind the part ahead. A follower
  on the tile and trackdir of the part ahead never steps past that part's frame.
- The speedprobe braking look-ahead counts a piece tile's own frames (`RoadTileFramesAt`), and `SingleWayOn` follows a
  pair's piece across it instead of reading the crossroads its road bits make.
- A vehicle on a piece looks 5 diagonal steps ahead for one to queue behind (`piece_dist_x`), about the 7
  units it sees on a straight road.
- `RoadVehCheckOvertakeHalfPiece` overtakes along pieces in one direction, in the piece's other lane, when the run
  ahead for 2 + length/8 tiles offers the way, holds no light and nothing in the way. Carriageway tiles ahead carry no
  oncoming traffic, so it searches only two-way tiles.
- `MoveHalfPieceFramesAcross` moves the front to the other lane's frame nearest along and every other part as far,
  since the lanes differ in length on a tile. A lane change waits until every part arrives exactly, so an articulated
  vehicle keeps its spacing. Only a forced end (a breakdown, a stop tile) can move a part short.
- On a carriageway the overtake ends once nothing stands within 3 units of the home lane alongside, nor close ahead
  past the run's end (`RoadVehCheckFinishOvertakeHalfPiece`). On two-way pieces it ends at the stock timeout.
