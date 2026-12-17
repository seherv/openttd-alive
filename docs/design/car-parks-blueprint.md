# Car parks: blueprint

How [car parks](car-parks.md) are built and how a trip out of town starts from one (2026-12-17). Read before changing
`peep_parking.*`, the car park tile, a tour or a peep's way back from one. [Private cars](private-cars.md) holds the
blueprint of the drive, [kerb cars](kerb-cars.md) where a car without a bay stands, [tall blocks](tall-blocks.md) the
parking house's residents and the council's rule.

Fits the architecture: a car already ends its drive at a kerb, and a guest already goes out from a bed instead of its
home. A car park is one more place a tour starts from and comes back to.

## Words

- Mouth: the road tile a lot or house opens onto. Cars come off the road and go back onto it there.
- Bay: one car's place in a car park, a tile and a number. It is free, kept for a car on its way, or stood in.
- Trip: a tour, one of the days out to another town that a peep takes a few times a year, with or without nights away.
- Left car: a parked car whose owner rides a line. Any other parked car is in walk of its owner.
- Base: where a peep's trip starts and ends. A guest's is its bed, then the mouth while its car is left, then home.

## Parts

| Part | Where | Owns |
|---|---|---|
| Tile | `car_park_cmd.cpp`, the station switches below | Building, joining and removing tiles, what each tile is |
| Shape | `car_park.cpp` | Which tiles are one lot, where a wall goes, the mouths of each bay |
| Places | `peep_parking.cpp` | Who holds which bay, which car park a town's people use for trips |
| Drive | `peep_car.cpp` | The car, its bay and whether it is left |
| Trips | `peep_trip.cpp` | The tour from the base, the change from car to line and back |
| Demand | `peep_plan.cpp` | Counts an owner's tours at the stop of the car park it would use, so the plan routes them |
| Look | `car_park_draw.cpp`, the set's sprites | Ground, walls, plants, sign, and each parked car as its own owner's |
| Tool | `road_gui.cpp` | The button, lot or house, the preview |

## The tile

A new `StationType::CarPark` with `StationFacility::CarPark`, so a car park can stand alone as a station. A city needs
some where no line stops. It takes no cargo and reaches no industry.

| Field | Values | Bits |
|---|---|---|
| Facing, the side its street is on | 4 | 2 |
| Lot or house | 2 | 1 |
| Look, town or village | 2 | 1 |
| Part of a house | 4 | 2 |

6 bits of the 8 in `m5`. Walls, mouths and the sign are read from the neighbours when drawn, so nothing about them is
saved.

- Two tiles are one lot when they touch and agree in station, kind, facing, look and height.
- A lot tile has its own aisle along its facing, with 4 bays on each side. Aisles of tiles behind each other join.
- A column is the tiles of one lot behind each other. It opens onto the road when the tile before its front one is plain
  straight road. A column with no road of its own uses the nearest column of its lot that has one.
- A lot can be extended backwards and sideways. A drag must touch a road along its front, or extend a lot that does.
- The game picks the facing: the side of the drag with the most road along it, and on a tie the side the drag began on.
- The look is the town one where the road has a pavement, and an extension takes its lot's.

A new station type falls into every switch over the types. Each of these has its own case: the catchment (none), the
tile area, `AfterStationTileSetChange`, the tile description, the clear tool (rail or road laid over a lot asks for it
to go first), a bridge built over a lot (stays), autoslope, the station list and sign filters, the view's facilities.
Infrastructure counts 1 a tile and 4 a house, as the recount on load does.

## Trips out of town

Only tours use a car park: trips to another town for a day or for nights. Work, shops and outings never do, since
counting those as well went wrong in both earlier critic rounds. Tours are few, start only from home and need no job.

- **Which car park.** `PeepWorld::trip_parks` maps a town to the station whose car park its people use: the nearest one
  within 100 tiles with a free bay, a stop in walk of its mouth that leads to another town, and a road from the town's
  centre. The commute pass works it out when it first meets a peep of the town, so once an hour a town.
- **Who uses it.** An owner whose own stops lead to no other town. All 3 in 20 of a city count, also those who never
  drive in town. A company driver, a guest away and a platform worker do not, as with any drive.
- **Setting off.** `TourBase(index)` gives home, or the mouth of a free bay in the town's car park with the drive there.
  The town is drawn, the ride there and back looked up and the bed booked, all from that base. Then the car sets off
  instead of the ride, with its bay held.
- **Changing.** At the mouth the car is put in its bay and the owner looks up the ride again from there.
- **Left.** `car.place` is the mouth itself. No other trip ends on a road tile, so this needs no new field, and one
  function, `IsCarLeft(car)`, reads it.
- **Back.** `PeepBase(index)` gives the mouth while the car is left. Every way back from a tour asks it, as a guest's way
  to its bed does already. At the mouth the owner gets in and drives home, which ends the trip.
- **Driving meanwhile.** `CarAtHand(index)` is true for a car that is out and not left. It replaces each test for "has its
  car with it", so a guest does not drive off in a car two towns away.

The plan counts an owner's tours at that stop while a bay is free. So once the car park is full, demand stops rising.

## Cases

### Building

| # | Case | What happens |
|---|---|---|
| 1 | One tile beside a road, on each of the 4 sides | Opens onto that road |
| 2 | Road on two or more sides | The side with the most road, then the side the drag began on |
| 3 | No road on any side, or only a motorway, junction, bridge head or bend | Error that names what it needs |
| 4 | A drag 3 wide with a junction before the middle column | Builds. The middle column uses its neighbour's mouth |
| 5 | A drag behind an own lot, or beside it | Extends it, same facing and look |
| 6 | A drag against another station's lot, or a lot facing another way | Two lots. Each draws its wall on its own ground |
| 7 | Slope | Flat on a foundation at the height of its highest corner, only where the road before it is at that height |
| 8 | House on 2x2 | The same, with at least one mouth. Never extends and never joins a lot |
| 9 | Under a bridge | A lot with 2 levels of room, a house never |
| 10 | Joins a station, or stands alone with Ctrl | As a dock piece does, within the station's spread |
| 11 | Removed by the clear tool, the remove button or a company's end | One function removes a tile, or a whole house, and frees its bays |
| 12 | A lot's front tile is removed | The rest takes the next column's mouth, or has none. Its cars pull out at a kerb in walk. The station window says so |
| 13 | The road before it becomes a junction, gets lights or goes | Same as 12, asked when a car needs it |

### Trips

| # | Case | What happens |
|---|---|---|
| 14 | Own stop leads to another town | From home as now, no car |
| 15 | Own stop leads nowhere, or none, and a car park in reach leads out | Drives, parks, rides, visits, rides back, drives home |
| 16 | The same with nights away | The car stands in its bay for those days |
| 17 | No car, or a driver, guest or platform worker | As now |
| 18 | Car park with no line near its mouth, or lines within the owner's own town only | Not used |
| 19 | All its bays taken | The next nearest one from the next hour. With none, as now |
| 20 | Two owners, one bay left | The first to set off has it, the other has no trip that day, as with no ride |
| 21 | No road, a one-way road back, or over an hour's drive | Not used |
| 22 | A day trip that the drives make too long | A peep who stays over does, a homebody stays home |
| 23 | Waits too long to pull out, car stuck or lost | Back home as now. Bed and bay are given back |
| 24 | The line is gone when it parks | Gives back its bed and drives home. Counted as a missed trip |
| 25 | The lot is removed while it drives there | Arrives at the mouth, finds no bay and goes on by line. The car then counts as left at the kerb |
| 26 | The lot is removed while it is away | The same: the car waits at the mouth, undrawn or at a kerb spot |
| 27 | The road at the mouth is gone when it comes back | A lift home, as for any car with no road |
| 28 | The ride back ends at another stop | Goes on to the mouth from there, as a guest to its bed |
| 29 | No ride back | Strands, looks again each day, walks in the end, as now. The car is put away once it is home |
| 30 | Moves house while away | Drives to the new home from the mouth. Without a road there, a lift |
| 31 | Home gone while away | The car and its bay go with the owner, as now |
| 32 | Mouth in walk of home | It is never used, since that stop would be its own |
| 33 | Festival evening, outings from the bed | By foot and line. The car is not at hand |
| 34 | Family visit on a line | Not offered. 1 trip in 20 |
| 35 | Save, load and join in each phase of 15 | Goes on the same |

### Look

| # | Case | What is drawn |
|---|---|---|
| 36 | Each of the 4 facings, lot and house, both lot looks | The signed-off picture turned to that side |
| 37 | Each side of a lot tile: same lot, anything else, own mouth | Open, wall, gap in the wall |
| 38 | A car in each of the 8 bays | Its body and paint, the nose to the aisle's far side or near by its hash |
| 39 | A house at 0, up to a third, two thirds and more | More cars behind its openings |
| 40 | The first column of a lot | Sign and kiosk once a lot, in the company's colour |

Left out: cars seen driving inside a lot, since a car vanishes at the mouth as at any kerb. Parking fees. A lot on water
or on a half tile of diagonal road. People from outside who ride in to a car park at the city's edge, which comes with
the car-free centre.

## Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Lot and road | `CarParkMouths(tile)` | The command, the choice and the drive all ask it, the last two keep those a car can stop at. A house spreads its bays over its mouths by number. The drawing leaves out the passing causes, works and lights |
| Lot tile and lot tile | `SameCarPark(a, b)` | Symmetric, from saved bits only. Each tile draws only on its own ground, and draws a side only where it is not the same lot |
| House tiles | The north tile | Holds the 120 bays. One sprite set is cut from one picture, a part draws its own |
| Car and bay | `PeepWorld::bays` | Only `HoldPeepBay` and `FreePeepBay` write it. The list by tile is rebuilt from it |
| Bay and record | `peep_car.cpp` | Set off swaps the bay, a lost car and a lift free it, `ForgetPeepCar` keeps it only where the car came home to it. `FreePeep` frees it, and the pass when the home moved out of walk |
| Demand and ride | `trip_parks` and one `TripStop(tile, town)` | The plan counts at the stop the tour draws from, both from the mouth the bay gives |
| Car to line | `RideOnFromCar` | Called only from where a car parks. It ends in a ride, or in the drive home |
| Line to car | The arrival at `PeepBase` | The same test as a guest at its bed. Left ends there, since the next drive writes a new record |
| Where home is | `PeepBase(index)` | A table of every `peep.home` in the files of a tour says which ask it, kept as the list of `IsCarLeft` sites in [peeps-cars.md](../peeps-cars.md) |
| Tile removal and bays | `RemoveCarParkTile` | Every removal path comes to it, and it frees the bays before the tile goes |

## Data and count check

| Needs | Distinct states | Comes from | Values |
|---|---|---|---|
| Tile | 4 x 2 x 2, parts 4 | `m5` | 6 bits of 8 |
| A side of a tile | 3 | The neighbour's bits and road | Enough |
| Bay of a lot | 8 a tile | `slot` | `uint8_t` |
| Bay of a house | 120 | `slot` on the north tile | `uint8_t` |
| Bay state | 3 | Free without a holder, kept or stood in by the holder's phase | Enough |
| Left or not | 2 | `car.place` is a mouth or a building | Enough |
| Where the trip goes while it drives | One stop | `peep.target`, as while it rides | Enough |
| The stop of a town's car park | One station a town, or none | `trip_parks`, and the pass under way | Saved, since a client that joins mid pass must agree |
| A car from a bay pulling out | 2 | Its kerb is a car park's mouth | Enough |

Saved from `XSLFI_PEEPS` 12 as a new last block of `PEEP`: the bays, the kerb spots, `trip_parks` and the council's sums.
All of it is in the tick's digest.

## Invariants

| Holds | Checked by |
|---|---|
| A peep holds at most one bay and a bay at most one peep | The map and its reverse, `peeps_check` |
| Each bay held lies on a car park tile, below its count | `peeps_check` |
| A bay's holder has a record of Waiting, Driving or Parked, or has a car that is at home | `peeps_check` |
| A left car's owner is on a tour | `peeps_check` |
| Nobody who owns a car out is stranded unless the car is left | `peeps_check` |
| Trips counted from a car park match those ridden within a fifth | `peeps_cars` after a peep day on the user's save |
| Every bay has a mouth, or its car park is named in `peeps_parking` | `peeps_parking` |
| The longest tick of a day grows by no more than 3 ms | The tick times at the end of the pass |
| A client that joins stays in sync | `regress.sh`, 20 months |

## Skeleton

1. Done: the tile, the command and its removal, the bays, the house as a plain block. Rows 1 to 13 and 36 to 38.
2. [Kerb cars](kerb-cars.md), with full streets and the search taken out.
3. Trips: one owner driven through row 15 and 16 from a script, then every row. Then a lot at both airports of the user's
   save for some peep days: trips made against the count on the design page, flight seats and income.
4. [Tall blocks](tall-blocks.md) and the council's rule.
5. `tools/cars/park_rows.sh` plays every row and prints a line a row. Only then the art, the tool's picker and the
   windows are polished.
