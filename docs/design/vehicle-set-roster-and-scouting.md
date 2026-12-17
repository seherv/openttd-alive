# Vehicle set: roster, scouting and art decisions

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Our own NML set, a set of its own outside the game code. One roster, all of it buyable from the first day of any game
  whatever the start year, except the L0 maglev from 2030. Games start in 2020 (user, 2026-10-22, moved up from 2000 the
  same day, "life be damned"), so how vehicles ran before 2020 never decides a pick. The engine's default start year
  is 2020 and its default max train length 8 tiles, for the 16-car L0 (jgrpp 60825b4 and dde9e4d). The
  test saves still start in 1950 and move to 2020 at their next rebuild. Freight vehicles go by cargo kind, box, tanker,
  hopper, flatbed and livestock, plus a fridge box and a fridge tanker for perishables. It has road vehicles, trams,
  trains, ships and aircraft, sized and priced for the money table (Money). Pictures come from other sets: trains
  perhaps from 2cc Trains In NML, road vehicles perhaps drawn by Gemini with some borrowed, ships from Squid Ate FISH,
  aircraft from World Airliners Set, trams from Road Hog or eGRVTS, the less important ones from the base game.
- Scouting page (2026-10-16), each candidate's picture, years, speed, load, refits and length by mode and job, with the
  money table's fits marked (built by `tools/vehiclesets/`). Every model
  of 9 sets and the base game's three climates was bought in our build in 2100 with models never expiring. Its picture
  was cut from the depot window, a road vehicle's from the company's vehicle list. Its first and last years sold were
  read from a game played from its set's first model with models expiring. Prices below are our build's at medium costs,
  for scale only, since our set sets its own.
  - Trains: 2cc has 380 locomotives (£471,000 to £6.8 million, median £2.4 million against the table's £150,000) and 247
    multiple units, designed 1830 to 2040. Its wagons are generic by generation, 12 box vans, 5 tankers, 18 hoppers and
    12 flatbeds, with no fridge box, fridge tanker or livestock wagon, and they run £19,000 to £179,000 a year where
    base game wagons run nothing. Its one cargo multiple unit, the CargoSprinter, carries general freight. The base
    game's Oil Tanker, Coal Truck, Grain and Iron Ore Hoppers, Steel and Wood Trucks and Livestock Van fit the 20 to 30
    t wagon line (£30,000 to £34,000). Its Goods Van holds 16 t and it has no fridge wagon. OpenGFX+ redraws the same
    roster and adds a Refrigerator wagon of 25 t design. Arctic adds Food Vans and Paper Trucks (25 to 30 t), tropic
    Food Vans, Water Tankers, Fruit, Rubber and Copper Ore wagons.
  - 2cc Wagons in NML 1 (2ccWIN, scouted 2026-10-18) is 2cc Trains In NML's 120 wagons and coaches without its engines,
    as 2cc stood in 2017: the same names and, but for 16 mail coaches, the same design loads, some redrawn or
    recoloured, all drawn 2 px smaller. It turns the base game's trains off, so it runs only beside an engine set, and
    its wagons stand 2 px higher than a 2cc engine in the depot window. It has no fridge box, fridge tanker or livestock
    wagon either. Its boxcars default to livestock and take every food (5th Gen Boxcar (Type 2), white, 63 head design),
    its tankers take milk (5th Gen Tanker, dark grey, 95,000 L design). In our build its tankers take milk, fuel and
    goods, and its open wagons and hoppers grain and soybeans, at the full design load, ten times 2cc's, and its other
    refits often a tenth of 2cc's. Example: a player at Plardston running milk and cattle behind the Gravita on 2ccWIN
    alone sees a dark grey tanker that also carries oil and a white boxcar that also carries goods, so nothing on the
    train reads as a reefer or a cattle wagon.
  - Road vehicles: every set has a bus that fits the 30 seat line: the base game's MPS Regal Bus (31 seats, £20,000,
    running £7,009 a year), Road Hog's Glenmore Coach (30, £19,333), eGRVTS's Witsharp Principal (28, £6,833). No set
    has a 2 to 5 t food van. The nearest: the base game's Balogh Goods Truck, 7 t in our build, eGRVTS's 2 Horse Ice Box
    Carriage (8 t, sold 1701 to 1896), Road Hog's Tallyho Courier Truck (30 bags of mail or 15 t of food in its own
    set), the climates' Foster Food Van (17 t). Refrigerated trucks hold 14 t (OpenGFX+ Frazier) to 50 t (eGRVTS). Only
    Road Hog has fridge tanker trucks, the Edibles Tankers (24,000 to 40,000 L). eGRVTS has no livestock or fridge
    tanker trucks.
  - Trams: Road Hog has 37, with a freight tram of every kind, the smallest the Tin Hatch Courier Tram (48 bags of mail
    or 24 t of food in its own set) and the rest 48 t or more. eGRVTS has 30: passenger trams and 11 cargo trams that
    default to mail and refit to goods, food and chemicals, the smallest the 1 and 2 Horse Cargo Trams (15 bags or about
    7 t). It has no hopper, flatbed or livestock tram. Its Stanley 'First' (28 seats) and Altwin Steam (32) fit the bus
    line. OpenGFX+ has 3 passenger trams.
  - Ships: FISH has passenger ships and 10 freighters, none a tanker or reefer. Squid Ate FISH (25 models) and SHARK (71, with many of the same ships) add tankers, and reefers, edibles tankers and livestock ships of 200 t or more. Ship models never expire.
  - Aircraft: World Airliners has 59, all first sold from 1968: 51 airliners, the smallest the 48 seat ATR 42-300, and 8 general freighters. Its prices read high in our build, £367,000 to £11.6 million. The base game has 35, three of them under 50 seats (first sold 1929 to 1958).
- Known:
  - Another set's vehicle whose default cargo counts in tenths (food, farm produce, raw milk, fuel, goods, medicine)
    holds a tenth of its design load in our build, since `DetermineCapacity` scales only original vehicles. Road Hog's
    Merrivale Refrigerated Truck holds 30 t of fish in its own set and 3 t here. The page shows each vehicle's design
    load and marks the cut. Our set gives its own capacities, so this matters only to sets played beside ours.
  - Licences: 2cc, FISH, OpenGFX+ and SHARK are GPL v2 or later, Road Hog GPL v2, and Squid Ate FISH and 2cc Wagons in NML ship the GPL v2 text. eGRVTS is CC BY-NC-SA 3.0, which does not mix with GPL. World Airliners is GPL v3, so a set using its art must be GPL v3.
- Decided (user, 2026-10-18):
  - Gemini draws the food van, a small box van that looks like its 5 t, as the road vehicle test's van does (art/vehicle_test).
  - Trams come from Road Hog, a freight tram of every kind. Road Hog is GPL v2 only and World Airliners GPL v3, so the set ships as one file per mode, each under its art's licence: road vehicles and trams under GPL v2, aircraft under GPL v3.
  - Wagons (2026-10-18): 2cc's white 5th Gen Boxcar (Type 2) is the fridge box and its silver 5th Gen Tanker the fridge tanker. Neither 2cc set draws a livestock wagon, so cattle ride in OpenGFX+'s slatted blue Livestock Van, the one base game look behind 2cc's engines.
  - No aircraft under 48 seats. World Airliners alone, so a small town flies half-empty ATR 42-300s or gets no planes.
  - Trains (2026-10-18): a modern European roster from 2cc, drawn 1998 to 2010, which suits a 2023 start: the DB 261
    Gravita 10BB for light freight, the money table's £150,000 locomotive, the Arriva Lint 41 as the local unit, and
    the DB 182 Taurus for fast passenger and heavy freight. The BR 66 and the DB 185 TRAXX F140 left as redundant (user,
    2026-10-22), since the Taurus (8,600 hp, 295 kN, 230 km/h) beats the TRAXX in speed, power and price, and the BR 67
    and the SBB RABe 523 Flirt left later ([train-roster-and-track.md](train-roster-and-track.md)). Their trains stay in
    figures.py as unsold references, what real European rail costs: the BR 66's heavy freight train sets rail's money
    level, the two heavy trains pool the freight wagons' running and the BR 67's fast train the coaches', so no price
    moved. No shunter, so the money table keeps one locomotive price. The page's Trains shortlist shows each beside the others considered.
  - Defaults unless the user objects: ships stay Squid Ate FISH, as agreed.
  - Known: the base game's Livestock Van holds 250 units (25 t) for 25 head in our build, against the rule that an original vehicle carries its rated mass (Demand model, Units). Not chased, since our set gives its own loads.
- Decided (user, 2026-10-19), each beside the others considered in the page's shortlist for its mode:
  - Road vehicles: Gemini draws the 30 seat bus and every 5 t truck: the test picture's food van and bus, then a box
    van, fuel tanker, milk tanker, tipper, flatbed and livestock truck, two to a picture in three pictures, about 62
    cents with a new key. Road Hog's small trucks are drawn bigger or older than 5 t, so they stay out. Road Hog gives
    the Littleduke mail van, the Topley double decker (72 seats), the Acton coach (40, faster between towns, the first
    to cut if the roster shrinks) and its 1997 to 2001 trucks for 20 t box, reefer, tanker, dump and flatbed jobs. No
    bigger milk or livestock truck.
  - Trucks drawn (2026-10-19): Gemini drew the six 5 t trucks on the food van's cab, two to a picture: the box van in
    art/trucks_box, the milk tanker in art/trucks_tank, the tipper and flatbed in art/trucks_open, and the livestock
    truck and fuel tanker in art/trucks_stock_fuel, each folder with its cut sprites, a 3x preview and in-game shots of
    every view beside the food van. Decided (user, 2026-10-19): the first livestock truck, a box with vent slots, and
    the first fuel tanker read as vans at normal zoom, so they were drawn again, the livestock truck with open slatted
    sides and the fuel tanker with a round painted tank and round ends. Their old cells stay unused in the first two
    sheets. The food van's box was turned white by hand for fridge, its cab still in company colour. The milk tank is
    bare steel with a company colour band. Twelve tries cost 82 cents, so $3.16 of the $5 is spent.
  - Sized trucks drawn (2026-10-20): Gemini redrew the road freight at game length, in eighths of a tile against the
    bus's 8: the parcel van (4) in art/light_vans, the food and box trucks in art/light_boxes, the fuel and milk tankers
    in art/light_tanks, the livestock truck and tipper in art/light_stock and the flatbed in art/light_open (6 each),
    and the semi's 4 eighth tractor with box and reefer trailers in art/semi_boxes and tank, tipper and flatbed trailers
    in art/semi_bulk (7 each), so a semi is 11. The tractor and trailer are drawn and cut apart, and the game hitches
    them as an articulated road vehicle. Without the bus in the picture Gemini drew each light truck about as long as
    the bus, so their pictures carry it in the top row as a size guide. In-game line-ups on both axes, semis at a
    drive-through stop and semis turning are in art/road_sizes. The trucks_* pictures, the food van and the light trucks
    in art/light_vans are now unused. Nineteen tries cost $1.31, so $4.46 of the $5 is spent.
  - Trams: the two-car Twinhills for passengers, the Singing River courier tram for mail. Road Hog's freight trams are 24 t and more by design, so our set sells each one's front car alone, half a tile carrying a light truck's 3 t, in sets of 1 to 4 cars behind one driver.
  - Aircraft, all World Airliners: ATR 42-300 (48 seats), Embraer 190 (114, over the ATR 72-500's 74, so the seats step 48, 114, 180, 335), A320-200 and A330-300, and the ATR 42-300F and 747-400 BCF freighters. The set marks the A330 and 747 big, so they need a city airport or bigger.
  - Defaults unless the user objects: ships, all Squid Ate FISH: Sunk Rock Ferry, Pegwell hovercraft, Harbour Point mail
    launch, Meteor (box), Cape Spear Trawler (reefer, 124 t, over the Grindavik's 750 t, about two years of Plardston's
    vegetables), Eddystone and Yokohama tankers, Provence (milk), Whitgift barge and Maspalomas (bulk), Marstein
    (flatbed), Shark Island (livestock).
  - Known: Plardston (2,546 residents) eats about 1 t of vegetables a day, and its groceries reopen at half full with room for about 3 t, so even the 5 t van keeps part of its load aboard at one grocery. The figures weigh each load against shelf room.

## Checkpoint: our own vehicle set

our own vehicle set (user, 2026-10-16 to 2026-10-19, DESIGN.md Vehicle set), built as a set of its own outside the game
code, so it runs beside the build queue. Agreed: one roster that can all be bought from the first day of any game,
freight vehicles by cargo kind (box, tanker, hopper, flatbed, livestock) with a fridge box and a fridge tanker for
perishables, and road vehicles, trams, trains, ships and aircraft. Decided 2026-10-18: Gemini draws the food van, trams from Road Hog,
one set file per mode under its art's licence, no aircraft under 48 seats, trains a modern European roster from 2cc with
no shunter, 2cc's white boxcar and silver tanker as the fridge box and fridge tanker, OpenGFX+'s Livestock Van, ships
Squid Ate FISH unless the user objects. Decided 2026-10-19: Gemini draws the 30 seat bus and the six 5 t trucks, freight
trams sold as one car, the Acton coach kept, the Embraer 190 between the ATR 42 and the A320, and the rest of the page's
road, tram, ship and aircraft picks (DESIGN.md Vehicle set). Drafted 2026-10-19: every vehicle's load, speed, price and
running cost, weighed against store room, in the page's Figures section (DESIGN.md Vehicle set, Draft figures). Stepped
back 2026-10-19 (user): 5 t is a light truck's load, not a van's, so the numbers get a scale check first: real payloads
by vehicle class, what each town needs a day, running costs that count only driving time, then the draft's questions
again. The user picked slower cargo aging (28 times). Agreed 2026-10-19: loads by real vehicle class, a four-food
grocery truck, prices from a scheduled day's work (DESIGN.md Vehicle set). Decided 2026-10-19: road freight as a 1 t
van, a 3 t light truck and a 25 t semi, sizes shown by length, Gemini redrawing the light trucks shorter and drawing the
van and semis. Drawn 2026-10-20 and checked in game (DESIGN.md Sized trucks drawn), $4.46 of the $5 spent. Figures
redrafted 2026-10-20 (DESIGN.md Draft figures). User picks 2026-10-20: 8 hour working day, a 12.5 kg mail bag (mail may
pay well), semis to an edge-of-town transfer stop with light trucks taking loads in, freight trams at light truck loads.
Then the user asked for money as a function of real dimensions, not the other way round: price and running from a
vehicle's class and size, never its cargo's pay, the 8 hours only setting the level. Picked 2026-10-20: real proportions
within each mode, each mode's level set so the real order of what moving a tonne costs holds, fuel at 0.84 kg a litre
(DESIGN.md Draft figures, Decided). Planes picked 2026-10-20, a tenth over the van, with cost never what a mode is for
(DESIGN.md Draft figures, Decided). Trams in sets of 1 to 4 cars with real working lives, real trailers and a
multi-temperature reefer, picked 2026-10-20. Redrafted 2026-10-20 (DESIGN.md Draft figures): new-bus prices from orders,
real trailers, real working lives, tram sets and a semi's round of three towns. Picked 2026-10-20: the ATR 42 as the
smallest plane, the price shift, European limits with 40 t semis. Scouted again 2026-10-20 on frozen_ec8c53f, the page
rebuilt with the current shortlists. The page published 2026-10-20 (artifact YDsD1W9qHyiGrF6GpAr9DJ, version 6). Built
2026-10-22, every mode, base game vehicles no longer sold (DESIGN.md Vehicle set, Slices 1 to 6): road vehicles, trams,
trains, ships and aircraft. Picked 2026-10-22: the big bus and coach art and length, freight trams sold as built, start
money and loan kept. Picked later 2026-10-22: names and sounds as built, WAS's ranges and its ground, climb and landing
pictures with its boxes fixed, grain and beans with their own hopper loads, airliners carrying passengers and hold mail,
freighters every cargo but passengers. Games start in 2020 (user, 2026-10-22), while the standing save and
the money test map start in 1950 and move at their next rebuild. Built 2026-10-22 (main 2250edb to 04d1519): the plane
stats and defaults lines. Built 2026-10-23 (jgrpp 11ce4a4 to 8cbb862): the EUR rate 1, the engine defaults, and no
random delay on a no-preview engine's intro date, so the L0 sells from 2030-01-01 in any game, checked from a 2020 and
a 2028 start. The play build holds every set since 2026-10-23 (jgrpp 8cbb862), and the user's openttd.cfg starts new
games with the money table's settings: 2020, medium costs, a £550,000 loan ceiling and running costs per calendar
year. Decided 2026-10-29 (user): road vehicles on the realistic model at motorway speeds, lighter ones 130 km/h,
buses and semis 110 (vehicle-set-road-and-tram-builds.md Motorway speeds). Next: play, results through the checklist.
