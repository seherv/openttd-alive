# Car parks at stations

Step 2 of [private cars](private-cars.md). Everything but the car-free centre's look is agreed (2026-12-17). Read before
building anything where a car parks. [Blueprint](car-parks-blueprint.md): its cases, parts and joins. Cars without a bay
stand at the kerb or on a store's lot: [kerb-cars.md](kerb-cars.md).

## Agreed

- Owners drive to a station and ride on from there, only where the player built a car park: "the car park idea is nice".
- Its size caps how many cars come, and it shows them parked.
- Prices stay at the level of other infrastructure, since car parks do not bring many riders: "prices are frankly too
  much, these should be more like infra. i don't mind making them a bit more expensive if they actually bring lots of
  users to our network".

| | Open lot, town look | Open lot, village look | Parking house |
|---|---|---|---|
| Look | brown brick wall, round trees, planted beds | grass pavers, grit lanes, trees, log rail | brown brick decks, climbing plants, glass stair tower, planted roof with skylights |
| Ground | any size, tile by tile | any size, tile by tile | 2x2 tiles, one size |
| Cars | 8 a tile | 8 a tile | about 120 |
| Price | €600 a tile | €600 a tile | €6,000 |

- €600 is what an airport tile costs in the user's save, where a bus stop costs €500. A parking house costs as much as
  ten lot tiles and holds the cars of fifteen. The user on these figures: "prices make sense".
- Both get built: "i'd say both, the parking house must be a necessity in megacities". Lots come first (my pick).

## What a car park is for (user, 2026-12-17)

Four reasons, in build order. Traffic is none of them: "i'll back off on wanting to add too much traffic, a little bit of
traffic and seeing different colors on the map is enough for me".

1. **Flights and trips from a place with no line**: "airport parking is a very valid one actually, please test it". People
   with no line near home that leaves town drive to a station with a car park, leave the car there for the days they are
   away, and come back to it. Any station with lines out of town does, an airport first of all.
2. **A taller city**: a city builds its tall blocks only near a parking house ([tall-blocks.md](tall-blocks.md)).
3. **A car-free old centre**, with the car parks for it at the city's edge: "parking disuasorio in spain is about keeping
   cars out of the city centre i believe". Gets its own page and a mockup sheet before any code.
4. The council pays for the cars a car park keeps: "i agree with council paying you to have parkings".

## Counted on the user's save

Airport parking, over one peep day, for owners with a car road to the airport and no stop near home that leaves town:

| Airport | Owners with no line | Trips they would make | Passengers it handles now |
|---|---|---|---|
| Túnido-Mota | 290 in 2 towns | 14.2 a peep day | 1,064 a peep day |
| Villahormiga | 750 in 2 towns | 37.6 a peep day | 1,224 a peep day |

- So about 3% and 6% more passengers. A flight pays about €157 each way, which makes €4,700 and €11,800 a peep day if the
  planes have seats (estimate). Cars stand 2 days or so, 30 and 75 bays, 4 to 10 lot tiles (estimate).
- The old centres of the three cities hold 100 to 180 adults, and 7, 9 and 21 drivers a peep day end there. Closing one
  takes 31 to 36 bays, about 5 lot tiles.

## Dropped 2026-12-17

- Streets that hold one car for 5 road tiles, with drivers circling past that. Circling cost the buses nothing (85% of
  their speed with or without it), and cars standing in the lane cost them a third or more, which nobody wants.
- The council rule that counted cars with no place, since every car now has one.
- A car park as one more town need, which is "kinda boring". Parking fees and cars at festival evenings.

## Turned down 2026-12-17

- €4,000 a lot tile and €120,000 a parking house, as too much.
- The first parking house: "does not look realistic and make the cars look very toy like, but the idea is good". Its
  decks were 5.5 pixels high under cars 9 pixels high, and 26 bright cars filled the roof.
- The first town lot, asphalt with a low hedge: "fine but could use a bit more decoration, maybe walls or trees".
- A town lot with a hedge and cypresses, a pale house with a solar roof and round ramp, pale walls under the plants,
  and a brick house with cars on its roof.

## Rules proposed with the looks (mine, unless the user objects)

- Every parked car drawn on a lot is one owner's real car, in its own body and paint. On the decks the cars show in
  shade behind the openings, more of them as the house fills.
- The sign is the European white P on blue. Kiosk and stair tower roofs take the company colour.
- Parking is free with the ride, so the company earns only the fare.
- It joins a station like any other piece, within the station's spread, with one edge on a road. Every lot tile on the
  road has its own way in.
- The game picks the look, the town one where the road has a pavement and the village one elsewhere.

## How many riders it brings

Counted on a copy of the user's save (74 towns, 15,161 car owners), over every stop the company has:

- Owners make 3,153 car trips out a peep day. About 37 of them start within 30 tiles of a staffed bus stop and end near
  another stop, so a car park can win those. Airports are counted above.
- Owners with no stop on foot and one within a 60-tile drive number 799, over 25 stops. A resident beside a stop makes
  about 0.5 rides a peep day (council-sponsor-sites.md), so that is 400 rides a peep day at most. The real number is
  lower, since no line takes any of them to their job.
- The two airports and seven staffed bus stops have about 2,800 boardings a peep day.
- 13,703 owners live over 60 tiles from any stop, since the network covers few towns. The middle town has 147 owners, so
  a car park is worth most at a long-distance station with a few villages round it that no line serves.
- A bus stop in a village reaches all its adults, 4 times as many as a car park, which reaches only the owners.

## Art

- `tools/industrysets/car_parks.py` draws the guides, asks Gemini, cuts the picks and lays them with our own cars into
  a screenshot. Picks and cuts are in `art/car_parks/`.
- 4 bays a row and two rows a tile: a fifth bay runs our car sprites into each other.
- A deck is 8 pixels high, so a car fits under the next one. Lower decks make the cars look like toys.
- Trees, lamps, signs and kiosks need their own sprites, since a car can stand behind one and in front of another.
- The script paints the parking house's two signs on after the cut, so the picture Gemini draws has none.
- Drawn so far: lots with the road behind them on the right, and the parking house with the street on either front side.
  The lots' other road sides are still to draw. A house with its street behind can use the plain wall of each picture.
- Every edge and line of a guide is whole pixels (`flat`, `Wall` and `block` in the script) on a 320x180 canvas, where
  one of Gemini's pixel blocks is one game pixel. The first house had a 160 pixel canvas and the first lots had lines
  between pixels, and their lines came out "all jagged and cut off" (user, 2026-12-17).
- The village lot is drawn with the town lot's picture as its style. From the shop picture its trees came back flat and
  its rail broken. Gemini still leaves the front rail open at some lanes, so the cut closes it with a copied stretch.
