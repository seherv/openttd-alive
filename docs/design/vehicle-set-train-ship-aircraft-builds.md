# Vehicle set: train, ship and aircraft builds

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Slice 3 built (2026-10-22, main 434c7de): `trainset/`, our train set, grfid `OAI\05`, GPL v2 or later, cut from 2cc
  Trains In NML 3.1 and OpenGFX+ Trains 0.3.0 into `art/trains` with both licences and credits. Engines and wagons are
  sold from the first day of any game and never retired. The roster, its prices and the 2026-11-12 cut of the BR 67
  and the Flirt are in [train-roster-and-track.md](train-roster-and-track.md). Every price and running cost is within
  0.7% of figures.py, every speed and working life its figure's. Each wagon carries 25 t, 25,000 L or 250 crates and
  refits as the road set's body of its kind. The set disables every base game train and wagon in every climate, so
  nothing else is sold.
  - Decided (user, 2026-10-22): engines keep 2cc's model names and wagons take their figures' titles ("Box wagon").
    Grain and beans each get their own hopper load, recoloured from 2cc's sand load, grain in the colours of 2cc's
    grain gondola and beans a darker brown, where both showed sand. 2cc's own purchase pictures, the train beside its
    country's flag and a diesel or electric sign, suit the user, and "trim it to have less trains" meant only a few
    trains. Every wagon keeps the one livery it has, where stock 2cc paints each new wagon
    one of 4 at random. The Taurus and Lint run at their real power, 8,600 and 845 hp, where 2cc gives 11,266 and 422
    (one of the Lint's two 315 kW engines). The user's condition: each engine reaches its real top speed with its figure's train
    behind. 2cc's 5th Gen High Speed Mail Coach joins as a mail wagon, 2,000 bags, run in passenger trains or as a
    whole mail train, as mail rides trains today: Russian Post's vans in 72 long-distance trains in 2022, and whole
    mail and parcel trains in Western Europe, Royal Mail's until 2024 and Italy's from 2018 to 2022. Two fast trains join, passenger only, at their real power and
    top speed: 2cc's ICE 3 (DB 403) at 330 km/h on electric track, since Europe runs its fast trains on rail, and
    2cc's China Transrapid at 431 km/h on maglev track, Shanghai's German-built line and the only fast maglev in
    passenger service since 2000. Each sells as one fixed train that couples only to its own kind, the maglevs at
    their real length (user, 2026-10-22: high-speed trains sold in full) and the ICE 3 as 4 of its 8 cars (user,
    2026-11-12). 2cc's MLX01-901 joins as the L0 (user, 2026-10-22), sold from
    2030 at the Chuo Shinkansen's planned 500 km/h and 16 cars, 8 tiles long, on the same maglev track, though the
    real Transrapid and L0 run on different guideways. A vehicle's country never decides a pick, though the game is
    continental Europe (user: "you can use british, chinese or whatever trains wherever you please").
  - Defaults the user kept (2026-10-22): one livery each, 2cc's main one in company colours, the fridge box in white
    and the fridge tanker in silver (sheet in art/liveries). Weight and tractive effort are 2cc's. The Lint is two
    heads, 73 seats a head, and couples only to another Lint, as real multiple units and 2cc's do. The tanker shows the oil look for oil and fuel.
  - Measured: train_line.py bought every item for its figures and refits, then ran each design train on its own line
    for 4 months, the Gravita with 4 hoppers, the Taurus with 6 coaches, the Lint, the ICE 3 and the maglevs alone,
    the Gravita with one of each freight wagon, the Taurus with its coaches and a mail coach, and for heavy freight the
    Taurus with 12 hoppers (rerun on the cut roster 2026-11-12). Each filled 4 times to its capacity at one station and emptied at the other every time, and paid
    its cars' running in play. Only the set's own items were sold, each refitting to its generator's cargos alone.
    Shots of the purchase list, each depot and each line are art/trains/ingame_*.png. Measured 2026-10-22 (main
    988b88a to b158cea), each train loaded full on 240 tiles of flat straight track: every engine reaches its figure's
    top speed with its figure's train, half and double. With its figure's train, in tiles and in wall clock seconds at
    normal game speed (27 ms a tick): the Gravita reaches 100 km/h in 8 tiles and 6.6 s, the Lint 120 in 6 and 3.5 s,
    the Taurus 230 in 20 and 7.5 s and 120 with 12 hoppers in 5 and 4.2 s, the 4-car ICE 3 330 in 65 and 15.8 s (149
    kN over 205 t) and two coupled in 60 and 14.9 s,
    the Transrapid 431 in 42 and 10.1 s, the L0 500 in 36 and 7.4 s. The game moves a train at 100 km/h 3.6 tiles a
    day of 74 ticks, which makes a tile about 310 m and a tick 0.54 s of the train's own time, so the Transrapid's 42
    tiles are about 13 km in 3.4 min against the real 12.5 km in 3.5 min, and the L0's 2.5 min match the real 2 to 3.
    Heavy freight stops at 120, the speed of its wagons, as of real European freight wagons. The maglevs have no motor
    on board, so their power is set to match the real acceleration, an estimate: the Transrapid 5,500 hp, the L0
    14,000 hp. In the purchase list the mail coach costs £127,672 and £9,500 a year, 46 t, 2,000 bags or 250 crates of
    medicine, the ICE 3 £1,446,429 and £74,145, 217 seats, 1.9 tiles, the Transrapid £4,256,250 and £183,863, 464
    seats, 2.5 tiles, the L0 £8,509,822 and £518,160, 1,000 seats, 8 tiles. The Transrapid's and L0's prices and
    running, and the mail coach's, are estimates. The L0, introduced 2029-01-01 with no preview and sold a year later,
    sells from 2030-01-01 in a game started before 2029, since the engine adds no random days to a no-preview
    engine's intro date (jgrpp 8cbb862), and from the first day in a game started in 2029 or later. jgrpp checks a
    train's length only when cars are attached, so the 8-tile L0 is bought and runs at max train length 7, though
    the default is now 8.
  - Money test: redone on our sets (Money, Money test on our sets). tools/moneytest buys 2 Gravitas with 4 hoppers each, £201,622 a train against the table's £270,000, and times the first on coal, since no train carries mail. The start money and loan stay as they were (user, 2026-10-22).
- Slice 4 built (2026-10-22, main 45c5225): `shipset/`, our ship set, grfid `OAI\06`, GPL v2 or later like its art,
  cut from Squid Ate FISH 2.0.3's source PNGs and offsets into `art/ships` with its licence and credits. Twelve ships,
  sold from the first day of any game and never retired: the Sunk Rock Ferry, 100 seats, £498,333 and £23,923 a year,
  the Pegwell hovercraft, 400 seats, £997,052 and £114,230, the Harbour Point mail launch, 600 bags or 75 crates of
  medicine, £83,184, and nine freighters from the Meteor box ship at £71,964 and £6,527 a year to the Maspalomas bulk
  carrier at £559,851 and £20,154. Every price and running cost is within one factor step of figures.py, every speed,
  load and working life its figure's. Each freighter refits as the road set's body of its kind. The set disables every
  base game ship in every climate.
  - Decided (user, 2026-10-22): names are FISH's, sounds as built. Defaults unless the user objects: one livery each,
    FISH's own, and the Harbour Point's modern launch, which the user weighs on the livery sheet. Kept (user,
    2026-10-22): speed and running are figures.py's at any load, where FISH slows a loaded ship. The sea-only hulls (Pegwell, Yokohama, Maspalomas,
    Shark Island) run at 0.7 of their speed on canals. FISH's smoke and the base game's ferry and cargo ship horns.
    The Maspalomas loads in 6 steps, since a loading step is a byte. Mail by ship is the Harbour Point's.
  - Measured: craft_line.py bought every item for its figures and refits, then ran each on its own canal line for 4
    months. Each filled 4 times to its capacity at one dock and emptied at the other every time, and paid its purchase
    list running in play. Only the set's 12 ships were sold. Shots of the purchase list, each depot and each line are
    art/ships/ingame_*.png.
- Slice 5 built (2026-10-22, main 83745bc): `aircraftset/`, our aircraft set, grfid `OAI\07`, GPL v3 like World
  Airliners Set, cut from its NML source's PNGs and boxes into `art/aircraft` with its licence, credits and turboprop
  sounds. Six planes, sold from the first day of any game and never retired: the ATR 42-300, 48 seats, £491,667 and
  £47,518 a year, the Embraer 190 £879,167, the A320-200 £1,268,750, the A330-300 £2,587,500 and £301,488, and the
  freighters, the ATR 42-300F at the ATR's price and the 747-400 BCF at £4,139,583 and £338,857. Every price and
  running cost is within one factor step of figures.py, every speed, seat count and working life its figure's. The
  A330 and 747 are big planes and need a city airport. The freighters refit to the box, chilled and mail cargos,
  chemicals, rubber, milk, glass, steel and livestock by mass: the ATR 42-300F 9 t of goods or 720 bags, the 747 113 t
  or 9,040 bags. The 747 is cut from WAS's UPS livery, its colours in company colours. Default unless the user objects: UPS as the
  base, the others to pick from in art/aircraft/b747_liveries.png. The set disables every base
  game aircraft in every climate.
  - Decided (user, 2026-10-22): names and sounds as built, the ATRs playing WAS's turboprop sounds and the jets the
    base game's. Range is WAS's at its normal setting, in tiles: ATR 42s 165, Embraer 190 600, A320 1020, A330 1950,
    747 1365, so every plane flies the money table's 150 tiles. Each flight state shows WAS's own picture, ground,
    climb, landing and touchdown as well as flight, picked as WAS picks them. Their stray pixels were WAS's boxes: the
    ATR 42s' climbing view 7 sits 10 px right of its picture, cutting off the nose and taking in white page, and 13
    boxes run 1 or 2 px into the white page between pictures, a white bar at the plane's edge. The cut fixes both
    (main 92b44af). Its review found more boxes 1 or 2 px short of their art, the 747's grounded view 1 losing 9 rows
    of tail and wing, and offsets jumping 10 to 24 px between states (the A320's climbing view 7, the ATR's grounded
    view 7), fixed as part of the same pixel problem. The airliners carry mail in the hold beside their passengers, as
    real airmail mostly flies and as WAS's airliners do, and the freighters take every cargo but passengers. Real
    airlines (2026-10-22): postal services buy hold room on scheduled passenger flights, belly holds carry about half
    of all air freight, and express firms fly overnight mail and parcels in freighters.
  - Decided (user, 2026-10-22): prices and running are ours ("money is our thing here"), WAS's at its defaults pricing
    the ATR 42 under our Gravita. Running follows WAS's flight phases on our figure, which the purchase list shows, as
    WAS's table plays in the game: 100% taking off and climbing, 88% cruising, 91% in the holding pattern, 95%
    landing, 50% leaving the runway and waiting for it, 37% parked, loading and taxiing. The hold carries WAS's mail,
    1.25 t on the ATR 42, 2.75 t on the E190, 4.5 t on the A320 and 8.5 t on the A330 (100, 220, 360 and 680 bags),
    near what a full cabin's payload leaves. Freighters carry "anything processed": chemicals, rubber, milk, glass and
    steel beside the box, chilled and mail cargos, and livestock, which real freighters fly, never fuel, oil, coal,
    ore, sand, grain, beans or wood. Company colours only, no airline liveries, and every plane shows them: the ATR
    42s' fixed red stripe (index 181) turns to company colour and the 747, which has none, is cut from one of its
    airline liveries with the stripes in company colours. Speed is figures.py's in every flight phase.
  - Measured: craft_line.py ran each plane between two airports 40 tiles apart for 4 months, commuter ones or city
    ones for the A330 and 747. Each filled 4 times and emptied at the other airport every time, each airliner its
    seats and hold together, and each freighter took each cargo it refits to. In play each plane paid its flight
    phase's share of its purchase list running, the A330 37% parked to 100% climbing. Only the set's 6 planes were
    sold. A town allows only a few airports at the default council, so the check runs with a permissive one. Shots are
    art/aircraft/ingame_*.png.
