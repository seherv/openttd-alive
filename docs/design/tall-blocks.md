# Tall blocks and the parking house

A city builds its tall blocks only within a walk of a parking house with free bays (agreed 2026-12-17). Read before
changing which houses a city picks, `peep_tall.*`, or the council's parking rule. The house itself is in
[car parks](car-parks.md).

## Agreed (user, 2026-12-17)

- "conditioning vertical growth with a parking house is a very valid one", and before that "the parking house must be a
  necessity in megacities".
- "yes count residents' cars, don't stop homes yet": small houses keep coming anywhere, with or without one.
- "i agree with council paying you to have parkings".

## Why it needs a push of its own (counted on the user's save)

- No tall block stands in any of its 74 towns. The house set offers two, a small block of flats (40 residents) and flats
  (100), and allows them only near a stop where people arrived in the last month. That fits 234 of 1,616 house tiles in
  Villahormiga, 211 of 614 in Túnido-Mota and none in Casaburro.
- Where a block is allowed the plot has a house already. A town renews about one small house in 82,000 ticks, so even an
  allowed block would come once in many game years.

So the condition alone would change nothing. A city with a parking house and a busy stop also has to swap small houses
for tall ones, which is what makes the house worth building.

## Rules (mine, unless the user objects)

- Tall is a house of one tile with more than 30 residents.
- In a city, 10,000 residents or more, a tall block needs a parking house within 10 tiles that has a bay for each car its
  residents will own: 9 for 100 residents, 4 for 40. Towns under that build as before.
- While such a house stands, each growth step of the city first tries to swap one small house near it for a tall block.
  One try in 4 may build, so most new homes still go to the edge.
- A swap obeys what holds growth and renewal: empty homes, needs, food, power, building sites, protected houses, kept
  ground, offices' and promenades' plots.
- The people of the old house leave the map and newcomers fill the block, as renewal does
  ([moving-house.md](moving-house.md)).
- The block's car owners keep their cars in the parking house, so it fills up as the city rises, and the next block needs
  the next house.

## The council's rule

The full streets rule goes, since a car needs no place in the street any more. In its place:

- A city where a block could rise but for the bays asks for a parking house. Its figure is the bays missing for one more
  block of 100, 9 with no house.
- It pays €3 a car and month for the cars standing in the city's car parks, within its 10% share of the budget, also
  after it is met. A house full of cars earns its €6,000 back in 17 months, an empty one nothing.
- It ends after 12 months with no car in any car park and nothing to ask for.

## Blueprint

### Parts

| Part | Where | Owns |
|---|---|---|
| Room for a block | `ParkingHouseFor(town, tile, residents)` in `peep_tall.cpp` | The parking house within reach with enough free bays |
| The pick | `TryBuildTownHouse` | Leaves out tall types where that finds none |
| The swap | `TrySwapForTallBlock(town)` called by the growth step | Picks a small house, checks everything, then clears and builds |
| Residents' cars | `StepPeepParking` | Holds a bay for an owner living in a tall block |
| The wish and pay | `peep_council.cpp` | Reads `BaysMissing(town)` and the cars standing |

### Cases

| # | Case | What happens |
|---|---|---|
| 1 | Town under 10,000 | Builds any type as before |
| 2 | City, no parking house in reach | No tall type is picked, small ones as before |
| 3 | City, a house in reach with room, a free plot | Tall types are in the draw with their usual chance |
| 4 | The same, all plots built on | The swap |
| 5 | A house in reach with fewer free bays than the block needs | As 2 |
| 6 | Two blocks started before the first one's residents move in | Bays of a block going up are counted as taken |
| 7 | A house in reach but no stop with arrivals near the plot | The house set says no, so the small house stays. Asked before anything is cleared |
| 8 | The small house is protected, too young, of two tiles, an office, shop, hall, hotel, a container home, in a kept plot or the corridor or a promenade | Not picked |
| 9 | The city is held by needs, food, power, empty homes or its building sites | No swap, as no growth |
| 10 | The clearing would leave a neighbour with no way in | Not picked, as renewal |
| 11 | An owner in a block, its bay in the house | Comes home to the bay, walks home |
| 12 | The house is full by then, or full of travellers' cars | The car stands at the kerb |
| 13 | The parking house is removed | Its cars go to the kerb, the blocks stay, no new one rises |
| 14 | The city falls under 10,000 | As 1. Bays held stay held |
| 15 | A block comes down | Its owners' bays are free with them |
| 16 | No car set | No bays needed, tall types as before |
| 17 | Council: city with a busy stop in a spot with tall types, 9 bays missing | May ask for a parking house |
| 18 | Council: city with no busy stop, so no block could rise | Does not ask |
| 19 | Council: met, the house fills, no bay left for the next block | The same rule goes on, its figure rises again |
| 20 | Council: two companies' houses | Each is paid for its own cars |
| 21 | A lot instead of a house | Its cars are paid too. It gives blocks no bays, since a block's owners walk to a house |

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Pick and swap | `ParkingHouseFor` | The only code that says whether a block can rise |
| Swap and the house set | `HouseAllowsConstruction` with the bits the block is built with | Asked before the clearing, with the same answer after it |
| Swap and the plot's rules | The checks of `TryBuildTownHouse` and renewal, called and not copied | A new rule on plots holds for both |
| Block and bays | `OwnersExpected(residents)` | The share of `HasPeepCar` turned into a number once, for the room, the figure and the report |
| Residents and bays | `StepPeepParking` | The one place that gives a resident a bay |
| Wish and growth | `BaysMissing(town)` | Uses the same room count as the pick |

### Data

| Needs | Distinct states | Comes from | Values |
|---|---|---|---|
| Free bays of a house | 0 to 120 | `bay_holders`, less the blocks going up in reach | Counted when asked: a few times a month a city |
| A block going up | Yes or no | The map within 10 tiles | 441 tile reads, only in a growth step with a house |
| Whether a tile is right for a block | Yes or no | The map, the house set | Asked for 8 random tiles a try |
| Cars a company houses | One a city, company and month | `councils.parked`, as now | Sum over passes |
| Bays missing | 0 to 9 a city | Free bays at the review | Counted when asked |

Nothing new is saved. `councils.parking` shrinks to its passes.

### Invariants

| Holds | Checked by |
|---|---|
| Every tall block started in a city had a house with room that tick | A log line a start, `peeps_check` counts the rest |
| A swap never leaves an empty plot | The log's clears against its starts |
| Cities without a parking house build the same homes as before | `same_test.sh` with none built |
| A city with a house grows its residents faster, and not more than twice as fast | A year on the user's save with and without |

### Skeleton

1. The pick, the swap and the residents' bays, crude, with a log line each. A parking house beside Villahormiga's busiest
   stop on the user's save, a game year, a picture before and after.
2. The share of swaps set from that run. Then the council's wish and pay, and the text of both.
