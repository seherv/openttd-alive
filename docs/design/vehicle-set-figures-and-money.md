# Vehicle set: loads, prices, running costs and town days

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Draft figures (2026-10-20, open, redrafted at the agreed scale): the scouting page's Figures section gives every
  roster vehicle's load, speed, round trip, price and running cost, a day's work on one standard-save job and what one
  load means to its source and taker, plus a table of town days (data in tools/vehiclesets/figures.py, `uv run
  figures.py` prints it, and the scouting page shows it with no payback figures, since the user weighs a vehicle by what
  it does).
  - Loads: the parcel van 1 t, 80 bags at a real sack's 12.5 kg. Light trucks 3 t: the grocery truck in four parts by
    use a head (bread 0.7 t, dairy 0.8, protein 0.5, vegetables 1.0), one load a day's food for 2,600 residents,
    Plardston's size. The box truck carries 30 crates, the fuel tanker 3,500 L (2.9 t at fuel's real 0.84 kg a litre),
    the milk tanker 3,000 L, the livestock truck 3 t (about 5 cattle), the tipper and flatbed 3 t. A semi carries what
    40 t leaves after its tractor (7.3 t) and its trailer: the curtainsider 26 t (260 crates), the reefer 23 t, the
    multi-temperature reefer 22 t, the fuel tank 32,500 L of its 38,000 (27 t of fuel), the milk tank 26,500 L of its
    30,000, the tipper 26 t and the flatbed 27 t, at the European 40 t. The multi-temperature reefer splits its 22 t by
    use a head, as the grocery truck does (bread 4.8 t, dairy 5.7, protein 3.8, vegetables 7.7), a day's food for 19,000
    residents. Milk stays at our cargo set's 1 kg a litre, since no window tells real milk's 1.03 apart. Wagons carry 25
    t or 25,000 L, coaches 70 seats. Freight trams come in sets of 1 to 4 cars of a light truck's load, 3 to 12 t. The
    mail tram carries 3 t, 240 bags. The mail boat carries 600 bags, 7.5 t, about 6 days of Pradingtown's posted mail.
    The 747-400 BCF carries its real 113 t. Other ship loads are as before.
  - Prices: from each vehicle's real class and size: its real price new, its running an hour without capital and its
    real working life, at its mode's money level. Figures and sources sit beside each constant in figures.py. Most
    hourly costs and some prices are estimates. Road is set against the light box truck at £6,590 and £5.75 an hour
    driven. The van costs £3,950 and £3.83. A semi is its tractor and its trailer, each at its real price: £13,300 with
    a flatbed to £16,900 with a multi-temperature reefer, and £8.70 to £9.60 an hour, the driver most of it. Light truck
    bodies keep their real prices where they differ by more than about 15%: the grocery truck with its fridge £9,230,
    the fuel tanker £9,590, the milk tanker £8,990. The tipper, flatbed and livestock truck keep the box truck's price,
    and the van keeps one price. Buses come from new diesel orders: the 30 seat midibus £21,600 (real £180,000, beside
    McGill's 26 Enviro200s at £185,000 each and Ilawa's Urbinos at €245,000), the double decker £32,400 (real £270,000,
    beside Bluestar's Enviro400s at £312,500 and Bus Vannin's StreetDecks at £239,500) and the touring coach £33,500
    (real £280,000, beside Daish's Tourismos at £283,000). Second-hand buses ask 12 to 23% of new at 10 to 11 years old
    and a coach about 39%. A semi tractor asks about 42% at 5 years and 13% at 10, worn by over 100,000 km a year. So
    the user's €50,000 buses are about 10 years old. Every class gets its real working life, which the set gives each
    vehicle: van 10 years, light truck 12, semi tractor 7, curtainsider, reefer box and tipper trailers 13, a fridge
    unit 8, flatbed 17, tanks 18, midibus 12, double decker 14, coach 10, trams 30, diesel locomotives 30, electric 35,
    multiple units 30, wagons and coaches 35, cargo ships 28, tankers 25, ferries 30, fast craft and workboats 25,
    turboprops 25, regional jets 22, narrow-bodies 23, wide-bodies 25, freighters 30. A semi's life spreads its price as
    its tractor and trailer spread theirs, 8 to 9 years. What moving a tonne costs now spreads a vehicle's price over
    the 8 hour days of its life, not one year. So the long-lived modes cost less a tonne, and their levels rise: rail
    from 0.18 to 0.71 of road's level, ships from 0.12 to 0.69, trams from 0.15 to 0.42 and planes from 0.037 to 0.22.
    Each level keeps its real ratio: a BR 66 heavy train moves a tonne at 0.4 of a curtainsider semi, the big bulk
    carrier at 0.15, the passenger tram a rider at the big bus's cost, and the big freighter a tonne at a tenth over the
    van. Each road figure counts at its real speed, the semi and van 90 km/h and the big bus 80, so the motorway speeds
    of 2026-10-29 moved no other mode's prices (`Level.against_kmh` in figures.py). A Gravita then costs £162,000 and a train with its 4 hoppers £203,000, a BR 66 £289,000 and a train with its 12
    wagons £412,000. The passenger tram costs £184,000, a freight tram car £62,200 and a 4 car set £249,000. The ATR 42
    costs £492,000, the A320 £1.27 million, the big freighter £4.1 million and the big bulk carrier £560,000. A freight
    tram set runs £3,580 a year of driving with one car, £5,210 with two and £8,470 with four, the driver counted once.
    A tonne over its mode's trip, in curtainsider semis: big bulk carrier 0.15, heavy train 0.40, Gravita train 0.65,
    small ships 1.1 to 1.9, light truck 4.7, freight tram 5.6 with 4 cars to 6.6 with one, van 9.5, big freighter 10.5
    over 150 tiles, small freighter 21.7. So the decided order holds. A rider, in 30 seat city buses: big bus and
    passenger tram 0.50, the trains 0.79 to 1.11, hovercraft and coach 1.05, ferry 3.2, and over 150 tiles the A320 3.3
    and the ATR 42 5.6. The light truck's running a year of driving, which the purchase list shows, equals its price.
  - Town days over 30 tiles, every resident counted: Plardston's 2.9 t of food is one grocery truck trip a day, 3.4
    hours, and its 2,546 L of fuel 2.5 tanker hours. Pradingtown's 4.4 t of food takes 5.1 grocery truck hours, its 122
    rides 8.3 city bus hours and its 104 bags, 1.3 t, 2.5 van hours. Sontfield's 298 kg of food is a grocery truck trip
    every 3.4 days, so a village's food rides on a round of towns. Semis drop at Pradingtown's edge stop, 8 tiles from
    the stores, and light trucks take the loads in. The fuel semi comes every 8.6 days, a reefer of vegetables every 15
    days, the multi-temperature reefer with all the town's food every 5 days and a curtainsider of goods every 68 days.
    A semi's real job is a day's round of two or three towns (user, 2026-10-20). On a round from its maker to the edge
    stops of Pradingtown, Plardston and Sontfield, each 30 tiles from the last, a full load leaves the maker every 2.9
    days for the multi-temperature reefer, every 8.7 days for the vegetable reefer and every 39 days for the
    curtainsider of goods. Each round takes 6.7 hours and drops each town its use since the last load, the food semi 13
    t at Pradingtown, 8.5 t at Plardston and 0.9 t at Sontfield. Cargo for the later towns stays aboard at each drop, as
    cargo destinations route it. Straight to their takers, the coal semi works 2 hours a day for Pradingtown's power
    station and the steel semi 4.1 hours for Plardston's yard. On Pradingtown's food a freight tram of one car runs 6
    hours a day, two cars 3 and four cars 1.5.
  - Retimed (user, 2026-12-03): the table's trips were timed at stock pace, and vehicles drive twice as far a tick
    since 2026-11-19. Each trip model now carries its mode's pace (`TripModel.pace`, the share of the timed ticks a
    run and its stops take: road and tram 0.6, rail 0.78, ship 0.52, air 1), with loading as before.
    - Fuel: a set takes the fast year's fuel off its running cost, where it took the slow year's and the game burned
      the fast one. A big bus's set running falls from £4,360 to £2,970 a year of driving, a box truck's from £5,070
      to £4,230, the ferry's from £16,700 to £15,000.
    - Levels: a road vehicle makes about 1.5 times the trips a year at the same price, so a tonne by curtainsider
      semi falls from £1.57 to £1.00 over the trip. Each level is solved again for its ratio to road: rail 0.71 to
      0.54, ships 0.69 to 0.83, planes 0.22 to 0.14, trams 0.415 to 0.418. Price and running move with the level:
      trains cost 23% less, planes 37% less, ships 19% more, road and trams as before. A Gravita costs £124,000, the
      ICE 3 £1.11 million, the A320 £805,000, the big freighter £2.63 million, the big bulk carrier £666,000.
    - The paces were measured stop to stop on the standing save, on hops near the table's 30 tiles. The money test's
      box truck takes 1,866 ticks over 56 tiles against the table's 1,722. Its Gravita with 4 hoppers takes 4,346
      over 158 tiles against 5,737, since a long run at 100 km/h nears half the stock ticks. So a change of the
      table's trip length needs the paces measured again.
    - The order holds: a tonne in semis and a rider in big buses each move by under 0.4 (the ferry 7.8 to 7.5, the
      ATR 42 13.6 to 12.8, the rest by under 0.1). `python3 tools/vehiclesets/figures.py` prints the table.
    - One fare for every mode: full all year at £4.17, each passenger model pays its price back in 0.80 to 0.89 of
      the time its design gave at stock pace and £5.45 (bus 0.85, Lint 0.85, tram 0.86, ferry 0.80, A320 0.81).
      Before the retime a plane took 1.38 times its design and the ferry 0.64, which a fare by mode was to mend.
      The levels mend it, so the payment code keeps one fare.
  - Decided (user, 2026-10-20): an 8 hour working day, which now only sets the money level (a light truck £6,590). A bag
    of mail weighs a real sack's 12.5 kg, so mail counts in tenths as foods do. Pradingtown's 104 bags a day then weigh
    1.3 t, and mail pays about £240 a tonne, which the user accepts. Semis drop at a transfer stop on the edge of town,
    and light trucks take their loads in. Freight tram cars carry light truck loads. Then the user turned the money
    round (2026-10-20): a vehicle's price and running cost follow its class and size, never its cargo's pay. Within each
    mode they keep real proportions: against a light truck, a 1 t van costs about 0.6 and runs about 0.65 an hour, a 25
    t semi costs about 2.2 times and runs about 1.5 times, mostly the one driver each needs. So moving 25 t of food 30
    tiles, a £500 job, costs a van about £333 in running, a light truck £167 and a semi about £30. Each mode's level is
    then set so the real order of what it costs to move a tonne holds: ships cheapest, then trains, semis, light trucks
    and vans, with planes the dearest. Turned down: a flat price per tonne, where a semi is just eight light trucks, and
    real prices across modes, where a tram car costs about 40 light trucks and an ATR 42 about 250, so trams and planes
    never pay. Fuel weighs a real 0.84 kg a litre, not 1, so a full 36,000 L semi tank is 30 t. Defaults unless the user
    objects: the earlier draft's picks (real speeds, a train's running split by price, ship loads a week of the source),
    the tanker litres and the grocery split above. Planes (user, 2026-10-20): the big freighter a tenth dearer a tonne
    than the van, the draft's pick. Cost is not what a mode is for: planes earn their place by reaching what nothing
    else reaches (islands, mountains, distances no line crosses in a day), by speed, and by taking people to travel
    destinations. The player explores with transport rather than maximising money, so a vehicle is weighed by what it is
    and does, never by its payback alone. Trams (user, 2026-10-20): freight trams come in sets of 1 to 4 cars behind one
    driver, each car a light truck's load, as Zurich's waste tram and Dresden's CarGoTram ran, and every mode gets real
    working lives (a tram about 30 years, a truck about 10). Semis (user, 2026-10-20): a semi is a tractor and a
    trailer, so every trailer is a real kind at its real size, load and price, and the box and reefer semis stay. A
    multi-temperature reefer trailer carries all four foods, as supermarkets run. Bus prices get scouted again from new
    buses: the user found second-hand buses at €50,000, and accepts buses dearer than semis. Start money (user,
    2026-10-20): the start money and loan get set again for the new prices, so the start budget never limits the
    figures. Planes (user, 2026-10-20): the ATR 42 stays the smallest plane, since islands need flights even when the
    legs fly half empty, as real island airlines run them. The price shift is accepted (user, 2026-10-20): spreading
    each price over the vehicle's real working life brings every mode nearer its real prices, and the mode order holds,
    which need not be strict. Every weight and size follows European limits (user, 2026-10-20), so a semi weighs 40 t
    gross.
  - Known: at 8 hours the start money's road trial buys its 4 vehicles for about £26,000 and its train line's 2 Gravita
    trains for about £405,000 with their wagons, where the table counted £80,000 and £540,000. shortlists.py lists
    today's roster: the 1 t van, the seven 3 t light trucks and a semi for each of the seven trailers, each pictured
    from Gemini's art as the vehicle list draws it, the multi-temperature reefer and the milk tank on the reefer's and
    the fuel tank's trailer art, and the freight trams as 3 t cars sold in sets of 1 to 4. Road Hog's 20 t trucks and
    the Littleduke stay only as candidates turned down. The scout rerun on the frozen build (frozen_ec8c53f, 2026-10-20)
    found every model of every set with the same name, figures and picture as the published page, so only the Figures
    section and the shortlists changed. Estimates still stand where no new price was found: the multi-temperature
    reefer, the tank, tipper and flatbed trailers, the light truck bodies and the midibus. Defaults unless the user
    objects (2026-10-20): the multi-temperature reefer shares the reefer's art, as real ones look alike, and the milk
    tank shares the fuel tank's art in plain steel grey, as real milk tankers are bare stainless steel. Gemini drew
    neither apart.
  - Decided (user, 2026-10-19): our set ages cargo 28 times slower, so a peep day's wait for a load costs about 1% of
    the pay. Then the user stepped back: 5 t is a light truck's load, not a van's, since a real van carries about 1 t,
    so the figures wait for a scale check: real payloads by vehicle class, what each town needs a day, and running costs
    that count only driving time.
  - Agreed after the step back (user, 2026-10-19): loads follow real vehicle classes. A van carries 1 t (mail, medicine,
    parcels), Gemini's seven light rigid trucks 3 t, Road Hog's big trucks about 20 t, rail wagons 25 t. A grocery truck
    carries all four foods at once in compartments, four hidden parts with one food each. Price and running cost follow
    a scheduled day's work, not a full day of driving, since a vehicle waiting in its depot pays no running cost and
    wears none. Then the draft's questions again. Road freight comes in three sizes (user, 2026-10-19): a 1 t van for
    mail, medicine and parcels, a 3 t light rigid truck for town deliveries and a 25 t semi from factories to towns, the
    size of a rail wagon. No big rigid, so Road Hog's 20 t trucks and the Littleduke leave the roster. Sizes show by
    length: the van about half the bus, the light trucks about three quarters, the semi about 1.4 times. Gemini redraws
    the seven light trucks shorter and draws the van and one semi tractor that pulls a box, reefer, tanker, tipper and
    flatbed trailer, about $1.64. The drawing tool's stop moves from $4.50 to the user's $5 cap.
