# Cars at the kerb and on store lots

Every car somebody owns stands where its owner left it, drawn in its own body and paint (agreed 2026-12-17). Read before
changing `peep_kerb.*`, where a parked car is drawn, or which streets show cars. [Private cars](private-cars.md) holds
the drive itself, [car parks](car-parks.md) the bays a company builds.

## Agreed (user, 2026-12-17)

"kerb parking looks fine with 3 in 20 and i'm saying this kinda ignoring the entire premise of this parking need, i simply
like how it looks and gives the city some life." So it is a look, and never a need.

- It never blocks a lane: "i don't think it has to necessarily block traffic, i'd ignore that idea".
- Only in front of houses and cafés: "for stuff like government buildings i would not allow kerb parking, it's only for
  houses and cafes i think. industries look weird with it".
- Shoppers' cars stand in the bays drawn on the supermarket's own ground: "supermarkets have parking lots in their art
  and we're not using them lol. cars are parked in the kerb".

Picked by me:

- 3 city adults in 20 own a car, as in other towns. Only the former 1 in 20 drive to places in town, so traffic stays as
  it was. The others' cars move for a trip out of town through a car park.
- The town clinic's 4 drawn bays work as the supermarket's. No other store's picture has bays.
- Village streets have a grass verge and no pavement, so no car stands there.
- Residents with no room at the kerb leave the car on a store's lot, on at most half of its bays. A store has a shopper's
  car or two at a time, so its lot would look empty without them.
- Where the kerbs are full, they also stand in open car parks a company built near home, in every other bay at most. So
  a lot in a full quarter fills up, and the council pays for those cars.

## Blueprint

Fits the architecture: a car at home has no record and a parked one stands unseen at its kerb. Both get a spot to stand
on. Nothing else reads a spot, so no trip, count or pay changes with it.

### Parts

| Part | Where | Owns |
|---|---|---|
| Spots of a tile | `OpenCarSpots(tile)` in `peep_kerb.cpp` | Which spots of a road or lot tile a car can stand on now |
| Who stands where | `PeepWorld::car_spots`, written only by `TakeCarSpot` and `FreeCarSpot` | One spot a car, one car a spot |
| Search | `SeekCarSpot(peep, place, kerb)` | The store's own bays, else the nearest open spot with nobody on it |
| Moves | `peep_car.cpp` | Takes a spot where a car stops and frees it where one pulls out |
| Pass | `StepCarSpot(peep)` in the commute pass | Finds a spot for a car that stands, gives back one that closed or lies by an old home |
| Open car parks | `FindLotBayNear` in `peep_parking.cpp` | A lot bay for a car at home that found no spot |
| Look | `DrawStandingCar` in `car_park_draw.cpp` | One car in a bay, at a kerb or on a lot, the same code for all three |
| Place on the tile | `CarSpotStand(spot)` | Where a spot lies on its tile and which way the car faces |

### Cases

| # | Case | What happens |
|---|---|---|
| 1 | Straight flat road along either axis, with pavement, lamps or trees, a lived-in house or a café beside it | 3 spots on that side |
| 2 | The same with lamps | The middle spot is closed, since the lamps stand there |
| 3 | The same with trees | The spots a trunk stands on are closed |
| 4 | Next tile along the road is a junction, bend, crossing, stop, bridge or the like | The spot at that end is closed |
| 5 | Slope, road works, lights, motorway, half tile, zebra, level crossing, bridge, tunnel, stop, or a tile with the taper of a lay-by drawn on it | No spot |
| 6 | Grass verge, or no pavement | No spot |
| 7 | Beside a town hall, office, church, shop, school, farm, station, park, field or another road | No spot on that side |
| 8 | Houses on both sides | 6 spots |
| 9 | House of several tiles | Each of its tiles on the road counts |
| 10 | House going up, or emptied | None while nobody can live in it, by its type |
| 11 | Lot tile of a finished supermarket or clinic | Its drawn bays |
| 12 | The same going up, or on a slope | None while it goes up. On a slope it stands on a foundation, and so do the cars |
| 13 | Owner at home with no spot | Looks again each pass, about hourly, and the car stays undrawn until then |
| 14 | More cars than spots | A bay of an open car park in walk (29), else undrawn |
| 15 | The owner sets off | The car stays drawn while it waits to pull out, then goes |
| 16 | Its spot is on a road tile a car can pull out of | It pulls out there |
| 17 | Its spot is on a lot, or its road no longer lets a car out | It pulls out at a kerb near home as now |
| 18 | The owner waits too long and goes back in | The car never left its spot |
| 19 | Arrives at work, an outing, a visit | Takes the nearest spot within 4 tiles of where it stopped, or is not drawn |
| 20 | Arrives at a store with a lot | Takes a bay there first |
| 21 | Arrives home | Takes a spot near home and keeps it |
| 22 | The kerb closes or the house beside it goes | The car is no longer drawn at once, and looks again in the next pass |
| 23 | The owner moves house, dies, leaves town, turns 65 or comes under another town's share | Its spot is free at once when the owner goes, else in the next pass, also where the car came back to an old home |
| 24 | The car is lost, or left behind for a lift | No spot until its owner is home |
| 25 | Car with a bay in a car park | No spot, since a car stands in one place |
| 26 | The vehicle set has no cars | No spots are taken |
| 27 | Zoomed out, or full detail off | Not drawn, as lamps and trees |
| 28 | Save, load, join | The same cars on the same spots |
| 29 | An open car park in walk of a home whose kerbs are full | Takes a bay there, every other one at most, until the owner drives |

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Taking a spot and drawing it | `OpenCarSpots` | Both ask it. The drawing skips a car whose spot closed |
| Spot and car | The record in `cars` | A holder's car is at home, waiting or parked. Pulling out, a loss and a lift free it |
| Spot and bay | `StepPeepParking`, `ParkPeepCar` | A car stands in one place. A bay kept for it at the end of its drive is not a place it stands in, and goes when the drive does |
| Spot and pull out | `StandKerbs`, `TryPullOut` | Puts the spot's own tile first when it is a kerb in walk, then the kerb the car stopped at. Only pulling out frees the spot, so a car that waits stays drawn |
| Spot and arrival | `ParkPeepCar` | `car.kerb` stays where the car stopped. The way back asks the spot first, so it starts where the car is drawn |
| Lot and picture | `STORE_LOTS` | The item IDs of the store tiles with the bays measured in the picture. A new picture means a new measure |
| Lot and sprite order | `DrawStandingCar` | The store's picture is one box as high as the tile's, so a car on it gets a box over that one |

### Data

| Needs | Distinct states | Comes from | Values |
|---|---|---|---|
| Spots of a road tile | 6: 3 places on 2 sides | Read from the map when asked | 6 bits |
| Bays of a lot tile | 6, 8 and 4 | `STORE_LOTS` | Up to 8 bits |
| A car's spot | A tile and one of 8 | `PeepWorld::car_spots`, saved | 32 and 8 bits |
| Who stands on a spot | One peep or none | Rebuilt from that on load | 8 a tile |
| Body, paint, way it faces | 5, 16, 2 | The owner's hash, as on the road | The same car in both |

The user's save has about 18,000 cars. The digest keeps a running sum that each take and free updates, since a walk over
them every tick would cost more than all the drives.

### Invariants

| Holds | Checked by |
|---|---|
| A car stands in one spot or one bay, never both, and keeps at most one bay more for the end of its drive | `peeps_check` |
| A holder has a car that is at home, waiting or parked | `peeps_check` |
| The running digest equals a fresh sum | `peeps_check` |
| Cars out, rides and bus speed as before the change | `peeps_roadruns buses`, the car counts of the standing save |
| Drawing a full city costs under 5% more frame time | The frame time over Villahormiga with and without |
| A client that joins stays in sync | `regress.sh` |

### Skeleton

1. The spots, the table, the pass, the save, the digest and the check. All cases crude, one screenshot a case from the
   console and one over the three cities.
2. Then the lamps and trees by eye, the lot's bays by eye, and the frame time.
3. `tools/cars/park_rows.sh <dir> stands` plays rows 14 to 25, 28 and 29 as k14 and so on. The rest are looked at.
