# Vehicle set: road vehicle, tram and mail builds

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Slice 1 built (2026-10-20, main 9d7eeda): `vehicleset/`, our road vehicle set: the 30 seat city bus, the parcel van,
  the seven 3 t light trucks and the seven semis, each at figures.py's load, speed and working life, its price and
  running cost within one factor step (under 1.2%), and the length its art was drawn at. Every one sells from the first
  day of any game and never expires. `vehicle_game.py` played them all twice. Between the two runs it found every view
  at every zoom, though each run missed a few turn views that show for a few ticks (1 in the first, 3 in the second).
  Their capacities new and refitted match the figures.
  - Defaults unless the user objects: each body refits to every cargo of its kind, so each industry chain has a vehicle:
    the box bodies to goods, clothes, furniture, textiles, wool, fibre crops and plastics, the tanks to fuel, oil,
    chemicals and rubber, the tippers to grain, beans, coal, iron ore and sand, the flatbeds to glass, wood and steel,
    the reefer to the foods and medicine, the van to mail and medicine. Power and empty weights are estimates where
    figures.py has none: the bus 200 hp and 9.5 t, the van 130 hp and 1.8 t, a light truck 190 hp and 4.5 t, the tractor
    480 hp.
  - Known: the grocery truck and the multi-temperature reefer carry their foods in a drawn part and three hidden ones, so like the semis they use drive-through stops only.
  - Big bus and coach art options (2026-10-22), for the user to pick: Gemini drew three of each under the city bus as a
    size guide. Each was checked in game from a scratch copy of the set, every map view pixel for pixel. Contact sheets
    show each option's map views beside the city bus: art/big_bus/contact_normal.png and contact_2x.png, and the same in
    art/coach/. Each option's folder holds its cut sheet, sprites.json and a 3x preview. 8 pictures cost $0.55.
    - Big bus, the 72 seat double decker: `modern` has separate windows and company colour all over. `two_tone` is the
      same picture with a white upper deck. `glazed` has flush dark glass bands and an all-glass front. Pick: `modern`,
      since it keeps the whole body in company colour like the rest of the roster, and its two window rows read as two
      decks at normal zoom.
    - Coach, 40 seats: `touring` is a high-floor coach with a gray roof, luggage bay doors and wing mirrors. `white` is
      the same picture, white above a company colour skirt, with 3 stray company colour pixels in its white body (E and
      SE views), from the cut's cab pillar rule. `panoramic` has deep windows to the roof edge and a company colour roof
      with a gray air conditioning pod. Pick: `panoramic`, since its painted roof tells it from the gray-roofed city bus
      at normal zoom while the body keeps company colour.
    - Decided (user, 2026-10-22): both stay a full tile, 8 eighths like the city bus, one part each, so bay stops take
      them. A real double decker is about the city bus's 11 m, and a 40 seat coach is a 10 to 12 m short coach. They
      show their size by height instead: the decker 1.4 times the city bus, the coach 15% taller.
    - Decided (user, 2026-10-22): the picks `modern` and `panoramic`, wired (Slice 1 follow-up below). Another pick is
      one line, `BIG_BUS_ART` or `COACH_ART` in road_vehicles.py, then `make` in vehicleset/ and vehicle_game.py, whose
      proof goes in the new option's folder, so delete the old one's ingame_views.png.
  - Check reworked (2026-10-20, jgrpp f8b8c26): vehicle_game.py now poses every vehicle facing each of its 8 ways on a
    flat map, drives each turning semi into a corner and stops it as the tractor turns, and compares each part with its
    sheet at the place the game reports, through test commands in jgrpp. All 184 map views of the 16 vehicles match
    pixel for pixel, the multi-temperature reefer's shortened trailer included, and the whole check takes seconds. The
    old hunt took up to 46 minutes and never checked where a sprite sat against its vehicle.
  - Decided (user, 2026-10-20): no base game vehicle is sold in any mode unless the user approves that one vehicle. Our road vehicle set hides the base game's buses and trucks, and each later slice hides its own mode's.
  - Base game road vehicles hidden (2026-10-20): the set disables every one in every climate, so players, AIs and game
    scripts can buy only its 16. A base game vehicle already running in a save keeps running, but none is sold again, so
    autorenew cannot renew it. vehicle_game.py fails when its AI can buy anything else. Our industry set refuses arctic
    and tropic games, so there, on the base game's cargos, the set sells only the 9 and 6 of its vehicles whose default
    cargo the climate has.
  - Decided (user, 2026-10-20, the slice 1 follow-ups): the grocery truck and the multi-temperature reefer stay
    articulated and use drive-through stops only. The user raised deeper truck bays that take semis and hold more
    vehicles, a TODO.md discuss item, since the engine turns a bay stop's vehicle round inside its one tile and keeps
    every articulated vehicle out (roadstop.cpp). Mail gets no stopgap: NML weighs a whole unit in sixteenths of a
    tonne, so a bag counted whole weighs at least 62.5 kg, and the van's 80 bags would carry 5 t, five times a real
    van's 1 t and more than a light truck's 3 t. The 250 kg bag is the base game's mail, which our industry set kept.
    Slice 6 moves to the front of the queue instead. The slices stay one per mode, since the posed check makes each one
    quick. Default unless the user objects: trams use the posed check as it is, while trains, ships and aircraft keep
    their source sets' sprites and offsets, so their check buys every vehicle for its loads, refits and prices, and
    shoots each one in its depot and on the map, with no new pose command.
  - Slice 6 built (2026-10-22, jgrpp caa1b1d, main d41c971): a bag of mail weighs 12.5 kg. Our industry set makes mail a
    tenths cargo, as the foods are, with a x10 capacity multiplier and a weight of 125 kg per 10 bags. A unit stays one
    bag, which houses make, which pays £3 over 30 tiles, and which every window, graph and script counts, since a cargo
    counted in bags never shows tenths. Station ratings and the station list's bars count mail per 10 bags, as they
    count a food per tonne, so a stop with 900 bags waiting rates as one with 90 did. The engine has no mail case.
    Measured:
    - A full parcel van carries 1 t of mail where it carried 20 t. Over a hill of six levels, one a tile, it climbs at its full 90 km/h in 159 ticks, as it does empty, where it slowed to 21 km/h and took 405 ticks.
    - On the standard save, Pradingtown posts 104 bags a day at load, 95 in the first month and 101 in the second, where
      it posted 104, 95 and 102. Station 83, with about 900 bags waiting, rated 199 of a 199 target and now climbs to
      229 of 229 in two months. peeps_money shows mail at £3.00 a bag over 30 tiles, at multiplier 2560 where it was
      512.
    - Base game trains, ships and road vehicles carry 5 times their bags and load 5 times as many a step, since an
      original vehicle scales by a set's change to a cargo's multiplier: the Mail Van wagon 150 where it carried 30, the
      MPS Mail Truck 110 where it carried 22, the Yate Cargo Ship 800 where it carried 160. Aircraft keep their bag
      counts and load 5 times as fast. The money test, which runs the base game's vehicles, passes over 6 months, its
      mail train making 6 round trips of 5 times the load where it made 22. vehicle_game.py finds all 184 views,
      capacities and sold vehicles right. The standing regression run passed, 16 months of sync test with no desync and
      6 of play, and the bench took 10.7 s against 11.8 s for stock JGR on a shared machine.
  - Known: a 150 bag Mail Van weighs 1.9 t where the base game rated 7.5 t, against the Units rule that an original
    vehicle carries its rated mass. Our road vehicle set hides the base game's road vehicles, and slices 3 to 5 hide the
    rest. A vehicle set reading cargo weight (variable 47) gets mail's per 10 bags, as it gets a tenths cargo's. The
    engine weighs each vehicle part's cargo in whole tonnes, rounding down, so a van with under 80 bags aboard carries 0
    t, and the purchase list, which weighs a vehicle's whole capacity at once, can show a multi-part vehicle heavier
    than its details window. Weighing parts in grams and rounding the consist once (2026-10-22, direction B) would fix
    it, if light loads read wrong in play.
  - Slice 2 built (2026-10-22, main 4bcfb8e): trams in the road vehicle set, cut from Road Hog 1.4.1 into `art/trams`
    with its GPL v2 licence and credits. The two-car Twinhills seats 140 for £184,001 and £6,832 a year. The Singing
    River mail tram carries 240 bags, 3 t, or refits to medicine as the parcel van does, for £62,167. Seven freight
    trams, grocery, box, fuel tanker, milk tanker, hopper, flatbed and livestock, each sell as 1 to 4 cars of Road Hog's
    front car at half a tile, a light truck's 3 t a car, from £62,167 and £3,612 a year for one car to £248,668 and
    £8,456 for four, as the purchase list shows them. Every price and running cost is within one factor step of
    figures.py, and each speed and working life is its figure's. Power and empty weight are Road Hog's own: the
    Twinhills 1,200 hp and 37.8 t, the mail tram 600 hp and 21.6 t, a freight car 360 hp and 19.8 t.
    - Decided (user, 2026-10-22): one purchase entry per kind and car count, 28 in all, named like the road vehicles
      ("Box tram, 2 cars"). Every car repeats the front car's look, as Road Hog's trams do, which the user accepts since
      each freight car is drawn alike at both ends, a cab at each, with only its pantograph leaning with travel.
      Defaults unless the user objects: one look per kind: the tanker in Road Hog's fuel livery, the flatbed with no
      load drawn. Each body refits as the light truck with that body does. A set's list picture shows every car.
    - Measured: vehicle_game.py posed all 30 trams facing 8 ways beside the 16 road vehicles, 304 tram views and 184
      road views, every one pixel for pixel, with capacities and refits matching. tram_line.py ran each tram on its own
      20 tile line for 4 months: each filled 4 times to its capacity at one stop and emptied at the other every time,
      and its price, running cost, weight, power, speed and life in game matched the generator's. Mail and freight trams
      spark as Road Hog's do, and the Twinhills rings its bell.
  - Built 2026-11-13 (docs/design/city-transit.md Decided A): the Twinhills also sells coupled as "Passenger tram, 4
    cars", ID 50, its own front item with the whole vehicle's cost and weight, then the 2-car tram's second car three
    times. €368,000 and €11,700 a year, 280 seats at 70 a car. vehicle_game.py lines it up third, behind the grocery
    and tanker trams, since a passenger tram cannot lead at the strip's truck stop. The 2-car box tram left the line-up.
  - Slice 1 follow-up built (2026-10-22, main adf8c4e): the big bus and the coach in the road vehicle set, the road
    vehicles now all built. The big bus, the 72 seat double decker in `big_bus/modern`, costs £32,334 and £7,228 a year,
    the coach, 40 seats in `coach/panoramic`, £33,500 and £9,073, each within 0.3% of figures.py, at its figure's speed
    (then 80 and 100 km/h, see Motorway speeds) and working life (14 and 10 years). Each is one part of 8 eighths, item 16 and 17, sold from the
    first day and never retired.
    - Decided (user, 2026-10-22): named Big bus and Coach after their figures' titles, since figures.py names the Road
      Hog models they were scouted from. Defaults unless the user objects: empty weights are estimates: the decker 12 t
      (an Enviro400 MMC), the coach 13 t (a Tourismo). Power is in Motorway speeds.
    - Measured: vehicle_game.py posed all 48 vehicles, 504 views pixel for pixel, the big bus and the coach lining up
      behind the city bus on the X and Y strips, with capacities and the sold list right. tram_line.py became
      vehicle_line.py and runs every vehicle of the set on its own road or tram line for 4 months: each filled 4 times
      to its capacity at one stop and emptied at the other every time, most trams still carrying their 4th load at the
      end, and its price, running cost, weight, power, speed and life in game matched the generator's.
- Decided (user, 2026-10-29): option A, the city bus is no longer sold: "town bus + coach is all we need". The big bus
  is the town bus and the coach the faster intercity bus, at 130 km/h (user), names unchanged. The city bus and the
  big bus are both 1 tile long at 110 km/h and take the same room in a lay-by or yard, and the big bus seats 72 to its
  30. Item 0 keeps every property and its price, so city buses already bought keep running, but its front is
  `NO_CLIMATE`, so neither players nor AIs can buy it (`retired()` in road_vehicles.py). figures.py's roster, town days
  and seat order leave it out, and `BUS_COST`, the rider each seat's cost is counted in, is the big bus's: passenger
  tram 1.00, coach 2.23, trains 1.68 to 2.37, ferry 6.9, and over 150 tiles the A320 6.3 and the ATR 42 10.8. No price
  moved. vehicle_game.py's size guide row and the bay scenes' bus are the big bus, drawn the city bus's length.
  - Measured: vehicle_line.py ran all 47 sold vehicles with nothing wrong. vehicle_game.py checked 496 views pixel for
    pixel with capacities and the sold list right, no city bus sold. Big buses fill the bus lay-bys in bay_show and
    the bus yards in deep_bay_show.
  - Line-ups (2026-10-29): since lay-bys, the trucks and buses behind the semi drove past it in the stop's lay-by, as
    designed, and stood in the far depot, so the X and Y checks each waited out their timeout and the game saved
    before the tram check ran. Now each vehicle that can call at the stop waits to full load there and queues behind
    it, and the buses queue behind them. All three line-ups stand still, the semi drawn in its lay-by
    (art/road_sizes/ingame_lineup.png).

## Motorway speeds (DESIGN.md Vehicle set)

- Decided (user, 2026-10-29): no road vehicle reached the motorway's 130 km/h, so speeds went up "even if a bit
  unrealistic". Road vehicles run on the realistic acceleration model, each class with its top engine. Lighter vehicles
  top at 130, buses and semis at 110, under the freight wagons' 120. Trams keep 70. Price does not follow speed.
  - Coach 130 km/h, 510 hp (Setra TopClass). Parcel van 130, 170 hp (Transit Custom). Light trucks 130, 250 hp (MAN TGL
    12.250). City bus 110, 300 hp (Citaro K). Big bus 110, 350 hp (Volvo B8L). Semis 110, 750 hp (Volvo FH16).
  - On the original model power is ignored, each turn takes a quarter off the speed and a zigzag road holds 36 to 65
    km/h. The realistic model holds a vehicle in a curve to 75% of the road's limit and accelerates it by power and
    weight. Switch a game with `setting roadveh_acceleration_model 1`, and new games with `setting_newgame
    roadveh_acceleration_model 1`.
- Measured 2026-10-29: a headless test ran one vehicle a row from a stop up a ramp onto 50 motorway tiles, a jog of two
  bends and 40 tiles on, full except the empty semi. Old is the play set of 2026-10-28 on the original model, new this
  set on the realistic one. Tiles to 95% count from the motorway's first tile and from the jog. Ticks cover the 90
  tiles.

  | Vehicle | Top old, new | Ramp to 95% | Slowest in the jog old, new | Jog to 95% old, new | Ticks old, new |
  |---|---|---|---|---|---|
  | Coach | 100, 130 | 7 | 55, 99 | 3, 5 | 1935, 1499 |
  | City bus | 80, 110 | 4 | 51, 84 | 2, 4 | 2385, 1750 |
  | Big bus | 80, 110 | 7 | 51, 84 | 2, 5 | 2385, 1770 |
  | Parcel van | 90, 130 | 3 | 53, 101 | 3, 2 | 2134, 1475 |
  | Box truck | 90, 130 | 8 | 53, 99 | 3, 5 | 2134, 1503 |
  | Semi, 40 t | 90, 110 | 8 | 53, 82 | 3, 6 | 2134, 1788 |
  | Semi, empty | 90, 110 | 2 | 53, 82 | 3, 2 | 2134, 1737 |
