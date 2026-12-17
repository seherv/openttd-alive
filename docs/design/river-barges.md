# River barges

Water depth build plan step 5d ([water-depth.md](water-depth.md) Build plan). Read before adding river ships or push
convoys to the ship set. It holds the real ship classes, the art sources, the draft figures and the open Round 1. Ship
set items 33 on.

## Why barges

- Depth splits the water. Main rivers are 8 m deep near the sea and 4.5 m above, upper rivers and lakes 3.5 m, streams
  2 m. A ship sails a tile only with 0.5 m under its keel, and loads only to the draft that still reaches its next stop.
- The Whitgift barge is our only river cargo ship. It draws 3.5 m loaded, so it reaches the upper rivers only part
  loaded, and it carries 65 t.
- Real European rivers run on a few standard ship classes. Big sea ships stop at the river mouth and hand their load
  to motor barges and push convoys, as at Rotterdam and Antwerp. With barges, the deep port at the mouth becomes a
  hub instead of an end.

## Real classes in service from 2020

| Class | Length x beam | Draft loaded | Draft empty | Load | Cargo |
|---|---|---|---|---|---|
| Peniche (CEMT I) | 38.5 x 5.05 m | 1.8 to 2.2 m | about 0.6 m (est) | 250 to 400 t | grain, sand, gravel |
| Kempenaar (CEMT II) | 50 to 55 x 6.6 m | 2.2 to 2.5 m | 1.2 m | 400 to 650 t | bulk |
| Europaschiff (CEMT IV) | 80 to 85 x 9.5 m | 2.5 m | about 1.2 m (est) | 1,000 to 1,500 t | bulk, steel |
| Großmotorgüterschiff (Va) | 95 to 110 x 11.4 m | 2.5 to 4.5 m | about 1.5 m (est) | 1,600 to 3,000 t | bulk, containers |
| Tank barge | 110 x 11.4 m | 3.4 to 3.5 m | about 1.5 m (est) | about 2,800 t | oil, fuels, chemicals, LNG |
| Container barge | 110 to 135 x 11.45 m | 3.55 to 3.6 m | about 1.6 m (est) | 208 to 264 TEU | containers |
| Push lighter (Europa II) | 76.5 x 11.0 to 11.4 m | 3.1 to 4.0 m | about 0.6 m (est) | 2,000 to 2,800 t | coal, ore |
| Pusher | 35 to 40 m | about 1.8 m (est) | about 1.8 m (est) | none | pushes 2 to 6 lighters |

Convoys by CEMT class are 1x2 (Vb, 172 to 185 m, 3,200 to 6,000 t), 2x2 (VIb, 185 to 195 m, 6,400 to 12,000 t), 2x3
(VIc, 270 to 280 m, 9,600 to 18,000 t) and 3x3 (VII, 285 m, 14,500 to 27,000 t).

Sources:

- CEMT classes, en.wikipedia.org/wiki/Classification_of_European_Inland_Waterways.
- Kempenaar, doevemakelaar.nl broker listings, 50 m, 6.60 m, 400 to 600 t, 2.50 m at most, one ship listed at 59.96 x
  6.60 m with 1.20 m empty and 2.23 m loaded.
- Container barges, the Begej yard brochure (slideshare.net/shipyard_begej) with 110 x 11.45 m, 3.55 m and 208 TEU, a
  shipspotting.com entry with 135 x 11.45 m, 3.59 m and 264 TEU, Jowi class up to 135 x 17.5 m (project-emma.eu) at
  about 500 TEU (the-duesseldorfer.de). A Seine barge of 105 m carries about 50 TEU at 2,300 dwt
  (transportgeography.org).
- Tank barges, the LNG tanker Greenstream at 110 m and 3.46 m (ship-technology.com), its sister Greenrhine about
  2,800 dwt.
- Push convoys, the Thyssenkrupp pusher Neushoorn pushes 6 laden 2,800 t lighters over 250 m to Duisburg (aist.org).
  6-lighter units run only between Rotterdam and Duisburg, 16,000 t of coal and ore a day (portofrotterdam.com), about
  50,000 t a day over 240 km for the steel works (marinelink.com). A Danube Europa IIb lighter is 76.5 x 11.0 m and
  carries 2,000 to 2,100 t (mebspb.com). The Danube study's pusher with 4 lighters is 210 x 22.8 m at 2.7 m
  (navigation.danube-region.eu, Innovative Danube Vessel). Coupled units of a motor barge and one lighter are 172 m at
  3.60 m for about 5,000 t (rhenus.group).
- Empty drafts marked est are estimates. Only the Kempenaar's is from a listing.

## Fit to our depths

A ship needs its draft plus 0.5 m of water.

| Water | Depth | Loaded | Part loaded by the load cap | Empty |
|---|---|---|---|---|
| Main river near the sea | 8 m | every barge and convoy | | every barge and convoy |
| Main river above | 4.5 m | every barge and convoy | | every barge and convoy |
| Upper river, lake | 3.5 m | Kempenaar, Europaschiff | Whitgift, GMS, tank and container barges about 75%, convoys about 70% | every barge and convoy |
| Stream | 2 m | none | none | Kempenaar, Europaschiff, Whitgift |

- The Europaschiff is the ship that makes the upper rivers worth serving. It goes loaded where the Whitgift goes at
  three quarters.
- The draft readout already sums every part of a ship (`ship_depth.cpp` reads each part's cargo), so a convoy of
  holds needs no new draft code.

## Load, speed and price

- Load rule, game load = 65 x sqrt(real t / 350), with the Whitgift read as a 350 t Peniche. On this curve the
  Maspalomas's 1,440 t is a 170,000 t Capesize, so the set's sea ships and barges sit on one scale. A big bulk carrier
  fills about two 4-lighter convoys, as a real Capesize fills a few dozen lighters.
- Speeds real, as the tug and dredger are. The Whitgift keeps FISH's 29 km/h against a real 15, which the build can
  set real too.
- Prices and running from `figures.ship_real`, `figures.priced` and the set's running rule, burn from `ship_burn`.
  Game money.

| Ship | Load | Speed | Price | Running a year | Burn L/100 km | Drafts (dm) | Drawn tiles |
|---|---|---|---|---|---|---|---|
| Whitgift barge (today) | 65 t | 29 km/h | 126,508 | 6,528 | 150 | 35 / 15 | 1.0 |
| Kempenaar, 600 t real | 85 t | 18 km/h | 143,894 | 6,528 | 150 | 25 / 12 | 1 |
| Europaschiff, 1,350 t real | 128 t | 20 km/h | 175,138 | 6,703 | 181 | 25 / 12 | 2.2 |
| GMS, 3,000 t real | 190 t | 20 km/h | 211,701 | 8,023 | 225 | 35 / 15 | 2.5 |
| Tank barge, 2,800 t real | 184,000 L | 20 km/h | 283,512 | 9,093 | 221 | 35 / 15 | 2.0 |
| Container barge, 208 TEU, 2,000 t real | 1,550 crates | 20 km/h | 191,990 | 7,313 | 201 | 36 / 16 | 2.5 |
| Convoy, 2 lighters | 368 t | 15 km/h | 290,755 | 10,839 | 323 | 35 / 18 | 3 |
| Convoy, 4 lighters (2x2) | 736 t | 14 km/h | 405,529 | 14,857 | 473 | 35 / 18 | 3 |
| Small tanker (sea, today) | 140,000 L | 32 km/h | 248,657 | 8,030 | 190 | 80 / 45 | |
| Big bulk carrier (sea, today) | 1,440 t | 42 km/h | 559,673 | 20,164 | 684 | | 3.0 |

- Each lighter holds 184 t, a 2,800 t lighter on the load rule.
- The container barge carries a real 208 TEU barge's 2,000 t of goods as 1,550 crates and the box ship FISH's 100 t, an
  830 t coaster, as 1,000 crates, each on the load rule at 0.1 t a crate. `figures.ship_real` prices both by that
  weight, as every other ship. A full container barge is about 29 months of a 5,000 person town's goods at day length
  76, so it fills at a port that serves many towns.
- Each hull takes the cargos the road set gives the same body: dry bulk (grain, beans, slop, coal, iron ore, sand) for
  the motor barges and lighters, steel and wood on the Europaschiff and GMS too, oil, petrol, chemicals and rubber on the
  tank barge, goods and the other box cargos on the container barge.
- Drawn tiles set the `peeps_ship_length` badge and so the quay a ship needs. A convoy needs a 3-tile quay.

## Engine, one vehicle for a convoy

- JGR has multi-part ships (feature test `multi_part_ships`, callback 16 for ships, enabled by bit 4 of ship property
  12). Extra parts are hidden holds, not drawn, each refitted on its own. The front part's art can read the other
  parts' cargo, and callback EC008002 names each hold in the refit window. Code at `articulated_vehicles.cpp:43`
  (needs `GFTOF_MULTI_PART_SHIPS`), `articulated_vehicles.cpp:461` (ship parts hidden and virtual) and
  `ship_cmd.cpp:1575` (`AddArticulatedParts`).
- NML 0.9.0 has no articulated callback for ships and no feature test. So with holds our engine adds them from a badge,
  such as `peeps_ship_holds/<n>`, as it reads lengths and drafts.

## Art sources

- FISH 2.0.3 (7cc741b, GPL v2) lists many barges, but the Constance, Geneva, Danube small diesel and very large, Dieze
  container barge, Volgoneft 630 and Danube very large tanker share one placeholder sheet. Its own barge art is the
  Saint Marie tow (1860), the Volgoneft 270 tanker, the Danube livestock barge and the Danube small barge, which is
  our Whitgift.
- SHARK (EmperorJake, 3560b06 of 2023-07-27, GPL v2 or later) has finished sheets on the same FISH template, so
  `cut_ships.py` cuts them as they are, with load states. The Lutschine motor barge (295 t, white wheelhouse aft,
  3 liveries) and the longer Schipbeek (560 t, 4 liveries) fit the Europaschiff and the GMS. The Volgoneft 320, 540 and
  630 fit the tank barge. The Marquette is a tug towing 2 lighters in one picture. All are 1910s brown hulls, the look
  of our FISH ships.
- Unsinkable Sam (andythenorth, a37a999 of 2026-09-13, GPL v2) has a modern push barge hull at 128 px, a pusher at the
  rear of a flat lighter, and motor barge hulls at 44 to 128 px. They are hull pieces. Sam draws the cargo on them in
  its own compositor, and the sheets carry guide pixels at the waterline. So a convoy needs its lighters' loads drawn
  and the 2-lighter and 4-lighter pictures put together from the pieces.
- ATOV tugs and barges is CC-BY-NC-SA, which our GPL sets cannot take.
- No set has a container barge with containers, which Seedream draws as the tug was drawn.

## Round 1 (2026-11-21)

The user answered "the barges are fine, if that was your question" on 2026-11-22, after the candidate pictures, so the
picks stand: 1A, 2A and 3A.

1. Which river ships join. This decides which rivers a company can use and what the port at a river mouth becomes. It
   shows in the ship purchase list and on every river.
   - A, a full river fleet. The Europaschiff goes loaded up to the 3.5 m upper rivers. The GMS, tank barge and
     container barge carry more on the main rivers. Push convoys of 2 and 4 lighters carry the big bulk from a sea port
     inland. My pick, as each ship does a job the others cannot.
   - B, A plus the Kempenaar. A 1-tile barge for small quays and canals, close to the Whitgift.
   - C, a lean set. The Europaschiff, the tank barge and the 4-lighter convoy only.
   - Cost, about one ship set item and its art per ship. Convoys also need question 2.
2. How a push convoy works. It shows at the river mouth, where a big ship hands its load to barges, and in the refit
   and details windows.
   - A, one ship with holds. One picture per lighter count, each lighter a hold through JGR multi-part ships, refitted
     on its own and drawn full or empty. A convoy can carry coal in one lighter and ore in another. My pick.
   - B, one ship, one hold. One picture and one cargo for the whole convoy, like a big barge. The cheapest.
   - C, lighters left at quays. The pusher drops lighters to load and picks up full ones, so it never waits while they
     load. The most real and the most play, and new engine work for lighters as vehicles of their own.
   - Cost, A needs the holds badge read by our engine and a picture per lighter count. B needs only the art. C needs a
     new vehicle kind and orders.
3. Where the art comes from. It shows on every river and in the purchase list.
   - A, cut what exists, draw what is missing. SHARK's Lutschine, Schipbeek and Volgoneft 540 as they are, Sam's push
     barge hull for the convoys with their loads drawn on, and the container barge drawn new through Seedream. My pick,
     as SHARK matches our FISH ships and Sam gives the only modern pusher.
   - B, draw all of them new for one modern look, matched to each other but not to the FISH ships around them.
   - C, as A, with the SHARK hulls repainted to modern colours through the art pipeline.
   - Cost, A is about 3 cuts and 2 drawn ships. B is about 7 drawn ships. C adds the repaints to A.

## Build plan

- 5d-1. Motor barges, ship set items 33 on: the Europaschiff from SHARK's Lutschine, the GMS from its Schipbeek, the tank
  barge from its Volgoneft 540, and the container barge drawn new. Crate ships loaded by the load rule, the box ship
  too. Built.
- 5d-2. Push convoys of 2 and 4 lighters, one ship with a hold per lighter from a `peeps_ship_holds/<n>` badge our engine
  reads, drawn from Sam's push barge hull with their loads. Built (2026-11-22, jgrpp 09c11a38c5). The draft and load
  cap count each hold's mass, so holds of different cargos add up right ([ship-holds-code.md](../ship-holds-code.md)).
