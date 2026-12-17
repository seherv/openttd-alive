# Private cars

Code reference for the cars peeps drive themselves ([design and blueprint](design/private-cars.md), whose tables are
the rules). Read before changing `src/peeps/peep_car.*`, a trip's choice between walk, ride and car, or a hook a
company van passes through, since a car passes the same ones ([peeps-vans.md](peeps-vans.md)).

## The car

- A car is a `RoadVehicle` with `VehicleFlag::CompanyVan` and `OWNER_NONE`, told by `Vehicle::IsPrivateCar()`. It
  exists only while it drives. Each van hook in `peep_van.cpp` hands it to `peep_car.cpp` in its first lines.
- `PeepWorld::cars` holds one `PeepCar` by peep index from the choice to drive until its owner is home.
  `car_drivers` (vehicle to peep) and `car_ready` (next try by tick) are rebuilt on load, never saved.
- The owner sits in state `InCar` while the car waits, drives or was lost, off the wheel as in a van
  (`IsPeepOffSchedule`). Out or home is the peep's target, never stored.
- Ownership, body and paint come from `PeepHash(peep, CAR_HASH_KEY)`, so none of them is saved. Changing the key or a
  bit range gives every save other owners.
- The five bodies are items 51 to 55 of the vehicle set. `VehicleSetEngine` finds them, and with none of them in the
  set nobody drives.

## The choice

- `FindCarWay` gives the kerbs and the planned ticks, or nothing. `SetOffByCar` starts the trip. Both are used by the
  commute (`Depart`), roster duties (`FindDutyWay`, `SetOffForDuty`), and `DriveTo`, which outings, stores, family
  visits and the way home go through. `FindDriveJob` looks for a job only a car reaches.
- The drive is planned by the van planner: `PeepVanDriveTicks` searches by driving time and adds a van leg's
  allowance, `PeepVanLeastDriveTicks` is the least a distance can take. Places are looked at up to
  `PEEP_CAR_REACH_TILES` away, and a drive planned over a peep hour is none.
- With no car out, only a trip that starts at the owner's home can take one, since the car stands there.
- A ride's ticks are asked before any road search, since the search is what costs. A trip searches at most 3 kerb pairs.
- `CarKerbs` takes only kerbs a walk joins to the place, in an order by the peep's hash. Owners of one building spread
  over its kerbs, and each one's home kerb stays its own until the road changes.

## On the road

- `StepPeepCars` runs once a tick: it lets waiting cars pull out, the longest waiting first, and sends owners of lost
  cars home. A car waits while a vehicle stands at its kerb or a town on its way is full (`CarRoom`, 1 for 12 houses).
- A lost car only marks its record, since a vehicle can go inside a deletion. `LiftPeepHome` then sends its owner home
  on the next tick, as night workers go.
- A new way to lose a road vehicle must reach `LosePeepCar`, which the van's hook for a deleted vehicle does.
- Paint: `GetEngineColourMap` returns `SPR_CAR_PAINTS_BASE` plus `PeepCarPaint`. The sprites are in
  `media/baseset/car_paints.grf`, written by `tools/carpaints/car_paints.py`.

## Tests

- `tools/cars/rows.sh <dir>` plays every row of the blueprint in about 5 minutes and prints a line for each. Set
  `CARS_OLD_SET` to a vehicle set from before the cars, or rows 27b and 34 are skipped.
- A new case gets its row in the blueprint, its mishap in `peep_car_cases.cpp` and its check in `tools/cars/rows.py`.
- The standing save starts at 01:00: to work from tick 12,000, lunch from 21,000, home from 28,000, out in the evening
  from 32,000, the next morning from 55,000. Its stores are near empty, so the script stocks them first.

## Measured (standing save, 2026-12-17)

- About 27,200 drives a month (4 peep days), half of them home. A drive is planned at 1,095 ticks and takes 947, and
  1 in 65 takes longer than planned.
- In the rush hour a tick costs 0.57 ms with cars and 0.20 ms without, of the 27 ms a tick has.
- Company buses keep 85.5% of the speed the road allows with cars and without. They spend 0.6% of their moving time
  slowed behind a vehicle in place of 0.3%.
- Lines carry 6.4% fewer peeps, 66,089 boardings in 3 months in place of 70,619.
