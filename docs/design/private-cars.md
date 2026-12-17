# Private cars

Who drives, how far, the five cars, their paints and car parks are agreed. Plain car trips are built
([peeps-cars.md](../peeps-cars.md)), car parks are next. Read before building anything where a peep drives. The first
note was 2026-10-20: some peeps drive their usual trips in their own cars, public transport stays the focus, and the
game never becomes a city builder.

## Raised (user, 2026-12-16)

- "they shouldnt be a main part of this but they would make the world look more alive (and streets busier obviously,
  which is an interesting challenge). i was thinking of 5% of all trips happening on private cars very randomly".

## Measured on the standing save

- One month (174,344 ticks, 4 peep days), 216,512 residents, 127,521 adults, 86 company vehicles: about 333,000 trips
  a peep day wholly on foot and 17,900 by ride. 59,789 people have a job, 2,646 of them ride to it. 48,219 look for
  one while 83,193 jobs stand open.
- Extra traffic, with company vans (`peeps_van many`) standing in for cars in the 20 biggest towns from 7:00, the
  first 3 towns getting 5 times the rest. A normal speed tick is 27 ms.

  | Vans sent | Road vehicle cost a tick | Bus speed against what the road allows |
  |---|---|---|
  | 0 | 0.05 ms | 85.7% |
  | 537 | 0.40 ms | 85.3% |
  | 1,529 | 0.93 ms | 84.6% |
  | 2,859 | 2.2 to 3.0 ms | 83.8% |

- One city centre (Puerto de la Merced, 22,369 residents, vans within 12 tiles): of 227 vans 32 were still out after
  3,500 ticks, of 412 vans 181 were. So about 400 at once clog a centre and 230 only queue.
- Towns stand far apart. Of the 37 biggest places below the 3 cities, 5 have a bigger town of 3,000 or more within 100
  tiles, about an hour's drive, and 21 within 200. Roads joined all 16 pairs of towns tried.
- Drives timed with vans: 65 tiles between a village and Puerto de la Merced took 1,034 to 1,124 ticks, 35 to 37 peep
  minutes. 800,612 to 668,612, 132 tiles apart, took 4,067 ticks, over 2 hours.
- A car parked at the kerb stands half on the pavement, which takes 3 of a tile's 16 units a side, and leaves both lanes
  clear.

## Attack

- 5% of every trip is few cars. Nearly all trips are walks under 10 tiles, so a car drives about 100 ticks, 3
  seconds, and about 50 are out at once on the whole map (estimate).
- A random draw a leg breaks trips: a peep who rode the bus to work has no car there to drive home. The draw must hold
  for the whole way out and back.
- Cars that only replace rides are too few to see. 1 in 20 of the 2,646 who ride to work is about 130 drivers on the
  map. So a driver must be able to reach a job no line serves.
- That reopens a side of the call against a vehicles cargo
  ([industry-set-scouting.md](industry-set-scouting.md)), that peeps with cars drive past the network. A fixed small
  share bounds it.

## Agreed (user, 2026-12-16)

- A hybrid of fixed owners and cars for trips no line serves: "i'd do a hybrid of b and c".
- Fewer cars in bigger cities, more for people who live far out: "people from bigger cities would prefer less cars, it's
  people who live very far who tend to prefer/need a car".
- Few passengers lost: "i dont want to take too many passengers away from our systems".
- 3 adults in 20 own a car "for now".
- The longest drive is 1 peep hour, about 100 tiles: "i'd say 1 hour max".
- Worry to design for: "i don't know how challenging we can actually make it with our limited grid-like roads which
  seems quite easy to jam".

Turned down: 5% of all trips at random (about 50 cars at once on the map, and a draw a leg strands the way home), and a
flat 1 adult in 20.

## Proposed rules (mine, unless the user objects)

- Owners by home town: 3 adults in 20 in a city or town, 5 in 20 in a village under 3,000. Only 1 in 20 of a city's
  drive to places in town, the others' cars stand at the kerb but for a trip through a car park.
- An owner drives only when no line does the trip in 1.5 times the drive or less. A good line wins them back.
- 1 owner in 5 drives whatever the lines do, so served streets never empty. A good line loses at most 1 adult in 100 in
  a city, 3 in a town and 5 in a village.
- The drive compared is the one on ordinary roads, so a motorway moves cars off streets and never makes more drivers.
- A town holds at most 1 moving car per 10 road tiles, 142 in Puerto de la Merced, under the 230 that queued there.
  Past that, owners set off later, as people do round a rush hour.
- Jams then form only at narrow spots: bridges, level crossings, a town's one main road in, a bus stopping in the lane.
  The player answers with a bypass, a motorway, lights or lanes, and bus lanes can follow.
- Only players build motorways. Cars pick one when it is faster, since the road path search already charges for slow
  road. They pay nothing to use it.

## Second step: car parks (agreed 2026-12-16, after plain car trips work)

Owners drive to a station with a car park and ride on from there. Rules, looks, sizes and prices are in
[car-parks.md](car-parks.md).

## Defaults unless the user objects

- A car is a real road vehicle that queues and blocks, as the user asked of vans
  ([drivers-and-vans.md](drivers-and-vans.md)), reusing what keeps a van out of lists, costs and commands.
- It pulls out on the road beside home and stops at a kerb beside its destination. Where it stands then is in
  [kerb-cars.md](kerb-cars.md).
- Adults only, way out and back, and only where a road leads the whole way.
- It drives through every company's drive-through stops, waiting behind a loading vehicle.
- A drive counts nothing in town needs, wishes or company ratings, as a walk does. It costs and pays no company, and
  burns none of its fuel. A train never hits it.
- A click opens its driver's peep window.

## Look (drawn 2026-12-16)

- Five cars, drawn by Gemini and cut to game size, in `art/private_cars/`: small city car, saloon, hatchback, estate and
  SUV. The user on them: "i like them". From the side they run 12 to 18 pixels, where the parcel van runs 16 and the
  bus 30.
- The saloon was redrawn after that: as long as the estate, with headlights on its front view, which showed tail
  lights. Its row in `art/private_cars/town/gemini_picked.png` comes from another picture, drawn between the
  hatchback and the SUV with the family picture as the model. A close crop as the model makes Gemini draw far too big.
- The body is drawn in company colour slots, so one drawing takes any paint and needs no extra art. Each car draws its
  type and its paint at random.

### Paint (agreed 2026-12-16)

The user's worry: "them getting mixed uup with company colors, any way of changing that? i do like colored cars". An
orange car beside an orange company's buses does look like one of its vehicles. Picked, "yes to your suuggestion":

- Nine paints of our own that no company can pick. Out of 16 cars: ice, silver, wine, navy, petrol, tangerine and
  lemon 2 each, lilac and salmon 1 each. All but silver lie at least 18 from every company colour (mean Lab distance
  over a car's shades), where the two closest company colours lie 16 apart.
- Silver lies 14 from grey and 16 from white, so no car is silver in a game with a grey or white company. Its 2 cars
  turn ice.
- A set has no free sprite slots for paints of its own, so the game mixes them where it picks a vehicle's colours
  (`GetEngineColourMap`). The 8 palette entries each paint puts in the company colour slots 198 to 205:

  | Paint | Palette entries, dark to light |
  |---|---|
  | Wine | 70, 40, 41, 42, 43, 44, 45, 46 |
  | Navy | 198, 198, 198, 199, 200, 201, 202, 203 |
  | Petrol | 16, 154, 154, 155, 156, 157, 158, 159 |
  | Tangerine | 61, 62, 62, 185, 185, 186, 187, 188 |
  | Lemon | 64, 65, 66, 67, 51, 52, 68, 69 |
  | Lilac | 170, 171, 172, 172, 173, 174, 175, 176 |
  | Salmon | 74, 75, 76, 77, 165, 166, 167, 168 |
  | Ice | 156, 157, 214, 213, 213, 212, 211, 210 |
  | Silver | 17, 18, 19, 20, 21, 22, 23, 15 |

- Turned down: company colours less those in use, since each company takes about two colours off the streets, and pale
  green for dark green, which leaves the mix-up.
- Left out: brown, forest green and charcoal, which fade into the road, and gold and lime, too close to company
  colours.

Checked once cars drove: a car drawn over a stopped bus is passing it in its lay-by, and cars stand inside other vehicles
no more often than buses and lorries do among themselves.

## Blueprint (2026-12-16, plain car trips)

Fits the architecture: company vans already put a peep in a road vehicle the game drives, off the schedule until it is
put down. A car is the same with one peep, no company and no stops on the way.

### Parts

| Part | Where | Owns |
|---|---|---|
| Choice | `peep_car.cpp` | Who owns a car, which kerbs a drive uses, how long it takes, whether it beats the line |
| Trips | `peep_trip.cpp` | Where a peep goes and what it does there. Asks the choice after a walk, before a ride |
| Car record | `PeepWorld::cars`, by peep index | One car that is out, from the choice until its owner is home |
| Car tick | `peep_car.cpp`, once a tick | Waiting cars, and cars that were lost |
| Vehicle | `roadveh_cmd.cpp` through `peep_van.h` | Driving, queues, lights, stops, crossings, as a van |
| Paint | `GetEngineColourMap`, `car_paints.grf` | The nine paints, as recolour sprites of the base set |
| Bodies | vehicle set, 5 items never sold | The five drawings, 130 km/h |
| Peep window | `peep_view.cpp` | Now row, follow camera, the click on a car |

A vehicle is a private car when it is a road vehicle with the company van flag and no owner
(`Vehicle::IsPrivateCar`). No new vehicle flag.

### Record and its phases

`PeepCar {phase, kerb, to, place, towns, vehicle, ready, since}`. The record is there exactly while the car is out or
its owner gets a lift home from it.

| Phase | Peep state | `kerb` | `to` | Vehicle | Ends by |
|---|---|---|---|---|---|
| Waiting | `InCar` | Where it pulls out | Where it drives | None | Pulls out, or waits over an hour |
| Driving | `InCar` | Where it pulled out | Where it drives | Its car | Reaches `to`, or is lost |
| Parked | Any but `Home`, `InCar`, `Stranded` | Where it stands | None | None | The owner's next leg |
| Lost | `InCar` | Where it was lost | None | None | The next car tick |
| Lift | `Driven` | Where it was left | None | None | The owner is home |

- `InCar` is a new `PeepState`. Two helpers replace the lists that name states now: off the schedule (`Riding`,
  `InVan`, `InCar`) and on its way (those, `Walking` and `ToStation`). `MoveOut` is in neither, since a peep whose home
  goes while it drives is freed at once.
- Out or home is not stored: the peep's target says it, and is its home on the way home.
- `place` is the target the drive was planned for. An arrival with another target drives on.
- The vehicle finds its peep through a map rebuilt on load.

### Choice

`FindCarWay(index, from, to, ride)` gives a way or nothing. `SetOffByCar(index, way)` starts it. No trip does either
by itself.

1. A parked car comes first, whoever its owner is by now. A place in walk is walked to, and the car stays. Any other
   place is driven to from the car's kerb, after the walk back to it.
2. With no car out, only a trip from home can take one, since the car stands there. Its owner is an adult with a home,
   no company driver, no platform crew, with no stay in another town. It owns one by a hash of its index against its
   home town's share.
3. The line is asked before the road. A ride both ways wins when its planned ticks are 1.5 times the drive or less,
   unless the owner is the 1 in 5 who always drives. The straight distance at top speed is the least the drive can
   take, so a good line wins before any road search.
4. The quickest road between the two kerbs by the van planner's search, planned as a van's leg is, at most 1 peep hour,
   and from home a road back too. With no such road it tries the next kerb at each end, 3 pairs at most.

Places over 100 tiles away in a straight line are never looked at. The line's wait and walk are left out, which favours
the line.

The plan still counts a driver's commute as demand where lines join both ends, as it does for any worker. Without it a
new line all of whose workers drive never gets a route, and cannot win them back.

### Cases: the trip

| # | Case | What happens |
|---|---|---|
| 1 | Commute, no line | Drives out, parks, works, drives home |
| 2 | Commute, line within 1.5 times | Rides. The 1 in 5 drives |
| 3 | Commute, slower line | Drives |
| 4 | Night worker with no ride | Own car in place of the employer's |
| 5 | Roster worker, such as a shift plant's or a fish farm's | Leaves the drive's ticks plus slack ahead of the duty. Rides when the line serves that hour within 1.5 times |
| 6 | No job by walk or line | Looks at the 12 nearest open jobs within 100 tiles, industries first, the next 3 roads each morning, and drives next morning |
| 7 | Outing drawn at a home stop, poor ride | Drives to the place drawn |
| 8 | Outing with no stop near home | Drives to a town within 100 tiles, drawn by residents over distance |
| 9 | Family day visit with no route | Drives to the family town |
| 10 | Groceries beyond the walk | Drives to the nearest of the picks it can reach |
| 11 | Goods, clinic or meal out, then a second store | Drives to each store, then home from the last |
| 11c | Out on foot or by a line, then a store beyond a walk | No car, which stands at home. Rides or goes home |
| 12 | Any trip a walk reaches, the second store and the way home too | Walks. Home on foot ends the car's trip |
| 13 | Lunch from work | Walks there and back. The car stays parked |

Left out: kids, students and retirees (adults only), strolls and bars (walks), trips with a stay (the car stands
away for days), day tours and festival trips (their crowds leave by the line), school and clinic escorts, company
drivers (vans), platform crew (their boat), a job offered from the far end (`HireFromHomes`, since the owner finds the
same job in the morning), and the hourly second look for a ride (no road opens within the day). A parent whose way to
work has no walk and no ride never takes a kid to school, since its car stays home.

### Cases: the way

| # | Case | What happens |
|---|---|---|
| 14 | Many owners at one building | Each takes its own kerb of those within 4 tiles that a walk joins to it, by its hash |
| 15 | No kerb near home or the place | No car way |
| 16 | Both ends share a kerb | No car way |
| 17 | Quickest road over 1 peep hour, or none | The next kerb, then no car way |
| 18 | The best way starts behind the car | It pulls out on the other lane: one search a lane, the quicker wins |
| 19 | A queue stands at the kerb | Waits, tries again each peep minute |
| 20 | The town it leaves is full of cars now, or the one it drives to will be when it gets there | The same wait, first come first served. Waiting cars do not count |
| 21 | Vehicle pool full | The same wait |
| 22 | Light, level crossing, bus in its stop, motorway, one-way pair | As a van drives them |

A kerb is plain road with a straight way on, no light, no junction, no motorway, no road works and no stop. Both ends
use the same function, so a peep's home kerb on the way home is the one it left from unless the road changed.

### Cases: what goes wrong

| # | Case | What happens |
|---|---|---|
| 23 | Waited an hour at home | Stays home. A commute counts as a skipped day and drops its duty, so a job never reached is given up |
| 24 | Waited an hour at the place, or at a kerb near home no walk joins to it | A lift home |
| 25 | Road cut on the way | A lift home from there |
| 26 | Still driving after 4 peep hours | A lift home from there |
| 27 | Car deleted from outside | A lift home from there |
| 27b | Its set gone on load | A lift home |
| 27c | Its tile flooded | A lift home from there |
| 28 | No way home from the place | A lift home |
| 28b | Parked kerb gone or now a junction | Takes another kerb near where its owner is |
| 29 | The job ends on the way there | Arrives, then drives home |
| 30 | Home demolished | The peep leaves the map, and its car with it |
| 31 | Home moved while out | Drives to the new home. On the way already, it drives on from the old kerb |
| 32 | Becomes a company driver or books a stay while out | Goes home by its car first |
| 33 | Save and load in every phase, and a client joining | Goes on the same |
| 34 | Set without the cars, where their numbers are stock lorries | Nobody drives |
| 35 | A grey or white company starts or ends | Silver cars turn ice, and back |
| 36 | Older save | No car is out |

A lift is the car nobody sees that takes night workers now (`PeepState::Driven`), with its own words in the window from
the record. So an owner with a car out always gets home and is never stranded by it.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Peep state and record | `peep_car.cpp` sets both | `SetOffByCar`, the arrival, the lift and `ForgetPeepCar` are the only writers |
| Record and vehicle | The record | A car with no record deletes itself on its tick, as a van does. A deleted car marks its record lost |
| Vehicle tick and peep logic | `peep_car.cpp` | An arrival writes the record and puts the peep down in one step, as a van does. A lift is sent from the car tick, never from inside a deletion |
| Arrival and the place | `Arrive` | The car leaves the peep walking from the kerb to its target, as a van's rider |
| Trip code and parked car | `LeavePlace`, `HeadHome` and the next store | Each asks for a parked car before a walk or a ride |
| Coming home | `ArriveHome` and `FreePeep` | Both drop the record, whatever way the peep came |
| Home moved | Arrival | A target other than `place` means drive on, so moving house needs no hook |
| Kerb and place | One kerb function | A kerb counts only when the walk graph joins it to the place, so whoever parks there can walk in |
| Van hooks and cars | Top of each hook in `peep_van.cpp` | One line hands a private car to `peep_car.cpp`, so `roadveh_cmd.cpp` keeps its sites |
| Estimate and drive | Van planner's search | It picks by driving time at each road's limit, as the car's own search does ([routes](routes-by-driving-time.md)), and a van's leg time turns that into ticks |
| Paint and company colours | `GetEngineColourMap` | It returns a car's paint before the red a workboat wears and never caches it, so a company starting or ending needs no hook. Only a company's main colour counts |

### Data and count check

| Needs | Distinct states | Comes from | Values |
|---|---|---|---|
| Owner, always drives | 20 and 5 | Hash of the peep index, town size | Enough |
| Body and paint | 5 times 16 | The same hash, other bits | Enough. Nothing saved |
| Phase, and out or home | 4 and 2 | Record and peep target | Enough |
| Kerb | One a peep and place | Place, roads now, hash | Kept in the record, so a road change cannot move a parked car |
| Moving cars a town | One a town and tick | Driving records: the first and last 300 ticks of each drive, about 20 tiles | Counted in each tick a car wants out, nothing kept |
| Room a town | One a town | Its houses, which the game counts | 1 car per 10 road tiles, as houses measured on the standing save, at least 1 |
| When to try again | One a waiting car | `ready` | Sorted by tick and peep, rebuilt on load |

Saved: the records, as the last block of `PEEP`, from `XSLFI_PEEPS` 8. All of it goes into the tick's digest.

### Invariants

| Holds | Checked by |
|---|---|
| Phase and peep state match the record table, and nobody at home has a record | `peeps_check` and the loader |
| Every driving record has one car, and every car one record | `peeps_check` |
| A town never has more cars driving than its room | `peeps_check` |
| Nobody is stranded on a day it had a car way | `peeps_check`, from the trips that drove out |
| No company's vehicles, money, fuel or ratings change by a car | `peeps_check`: each company's vehicle and group counts equal a recount without private cars |
| A paint is never within 18 of a company colour in play | Script over the paint table |
| A client that joins stays in sync | `regress.sh` sync, 20 months |
| Rush hour costs at most 3 ms of a 27 ms tick, and buses lose at most 2 points of speed | `fps` from 12500 ticks to 40000 and `peeps_roadruns buses`, with and without the cars in the set |

### What the critic's round changed (2026-12-16)

Through traffic has no limit: a car counts only in the towns it leaves and drives to, and a kerb outside every town
counts in none. Everything else the round found is in the tables above.

### Skeleton

1. The five cars in the vehicle set, never sold, and the paints, one screenshot beside the signed-off sheet.
2. One real commute (row 1) through `Depart`, the choice, the drive, the place and home, with the save block, the digest
   and the checks. `peeps_cars` lists the cars out. Traffic and tick cost are measured here.
3. Every other trip of the first table.
4. The peep window, the click and the paints.
5. A script runs each row 1 to 36 on the standing save and prints a line a row. Only then polish.
