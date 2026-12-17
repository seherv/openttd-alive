# Curves and slopes

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Raised (user, 2026-10-29): "slopes and curves are too brutal of a speed hit. soften it a bit. same for trains
  actually".
- Found 2026-10-29 in the user's saves (Breeway 2020-05-08 and the running game's autosave): road vehicles on the
  original acceleration model, trains on the realistic one, both slope steepness settings 0. Their openttd.cfg holds
  `roadveh_acceleration_model = 0`, so the realistic model of the motorway decision
  (vehicle-set-road-and-tram-builds.md Motorway speeds) never reached their games.
- Before, in the engine:
  - Original road model (`roadveh_cmd.cpp`): each 45° turn step takes a quarter off the speed, so a corner of two steps
    keeps 56%. Each uphill height step keeps 232/256, and a slope tile climbs 8 steps, so one slope tile keeps 45%
    before acceleration wins some back.
  - Realistic road model: a curve holds a vehicle to 75% of its top speed or the road's limit, whichever is lower
    (`GetCurrentMaxSpeed`). A slope costs by power and weight against `roadveh_slope_steepness` (default 7%, the
    user's 0).
  - Trains on the realistic model (`Train::GetCurveSpeedLimit`): two bends within a vehicle length cap at 88 km/h, a
    90° turn at 61, wider bends at `232 - (13 - n)²` for n vehicle lengths between bends (111 at 2, 151 at 4, 231 at
    12), whatever the line's speed. With steepness 0 the user's trains feel no slope at all.
- Taken unless the user objects (2026-10-29): halve the road losses, raise train curve limits by a quarter.
  - Original road model: a turn step takes an eighth, an uphill step keeps 244/256. A corner keeps 77%, a slope tile
    68%.
  - Realistic road model: a curve holds 7/8 of the vehicle's top speed or the road's limit, whichever is lower.
  - Trains: each curve limit +25% before the rail type's and the tilt bonus: 110 for close bends, 76 for 90°, 139 at 2
    lengths, 189 at 4, 289 at 12.
  - The steepness settings stay: each game holds its own, and the user's are 0.
- Measured 2026-10-29, jgrpp `physics` d58ad85571 against `bridges` 5ffb184c3c. Road: the SpeedTest motorway jog (two
  90° bends 2 tiles apart, 130 km/h motorway) and a plain Road row (80 km/h) over a hill of height 2 (2 tiles up, 4 flat,
  2 down). Trains: a Taurus and 8 coaches, realistic model, steepness 0, the same on braking models 0 and 1.

  | Case | Before | After |
  |---|---|---|
  | Original road, slowest in the jog, 130 / 110 km/h vehicles | 58 / 54 | 94 / 84 |
  | Original road, tiles past the jog back to 95%, 130 / 110 | 5 / 3 | 2 / 1 |
  | Original road, ticks over the 90 motorway tiles, 130 / 110 | 1537 / 1776 | 1495 / 1740 |
  | Original road, slowest on the hill from 80 | 36 | 55 |
  | Original road, ticks over the 90-tile hill row | 2362 | 2325 |
  | Realistic road, slowest in the jog, 130 / 110 | 97 / 82 | 113 / 96 |
  | Train, one curve piece (bends within a vehicle length) | 88 | 110 |
  | Train, bends 3 / 5 half tiles apart | 132 / 168 | 165 / 210 |
  | Train, ticks over the tight piece, braking 0 / 1 | 660 / 713 | 632 / 669 |

  - A one-tile S jog (a left then a right 45° bend) has no train limit before or after: the engine reads one bend each
    way as a lane change. Bends farther apart than the train is long never limit it.
  - Realistic road hills cost by power and steepness and are unchanged.
