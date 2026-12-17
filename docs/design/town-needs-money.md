# Town needs: money scale and freight pay

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Money (agreed with the user 2026-10-09). Freight pays per unit times distance and a vanilla taker takes any amount,
  so income has no ceiling. The demand model caps the amount at the root, so prices follow it. JGR charges running
  costs per tick run against a 74 by 365 tick year, so a trip costs the same at any day length. Shape: prices as
  ratios of a load, a full load of the smallest vehicle over 30 tiles, so figures stay in the thousands. A vehicle
  costs about a year (48 peep days) of its own full-load income and its running cost is a third of that income, so a
  half-full vehicle breaks even. Rail, road, signals, bridges and small stops are cheap, so a player draws the network
  first and buys vehicles as the limit. Big rail stations cost by the platform, not the tile, while every road stop
  costs the same (user), station upkeep stays on and track upkeep near zero. Start money (user) builds a trial road
  network between two cities and a train line between two or three places, perhaps not at once. Finding customers, not
  the bank, limits growth, since most industries go unserved. Currency (user, 2026-10-22): the game is continental
  Europe and shows euros at €1 per internal £1 (jgrpp's EUR rate set to 1 at the next play re-freeze, where stock JGR
  shows €2), so every £ figure in this file reads as the same number of euros in game, the box truck €6,666 and start
  money €250,000.
  - Numbers at factor 1, a load being £100: income at 30 tiles £2 per 100 kg of food, farm produce, raw milk and fuel,
    £10 per tonne of coal, ore, sand, wood, oil, chemicals, metal, glass, plastics, rubber and textiles, £4 per crate
    of goods, £6 per crate of medicine, £2 per passenger, £3 per bag of mail, vanilla's distance and time curves kept.
    After the longer peep day and the faster vehicles a passenger pays £4.17, since people ride fewer times a tick
    ([longer-peep-day.md](longer-peep-day.md)).
    Prices: road tile £100, rail tile £150, signal £100, bridge or tunnel £300 a tile, bus or truck stop £500 each,
    first platform £500 a tile, each further platform £5,000, road depot £2,000, rail depot £3,000. Vehicles: 5 t van
    and 30 seat bus £20,000 running £7,000 a year, 25 t wagon £30,000, locomotive £150,000, a train of four running
    £100,000 a year. Start: £250,000 cash, £550,000 loan ceiling, 2% interest. The road trial (60 tiles, 4 stops, a
    depot, 4 vans) costs £90,000 and the train line (150 tiles, 3 two-platform stations, 10 signals, a depot, 2 trains
    of four) £590,000. Set in the engine's price table, since base cost GRFs only step by powers of two.
  - Money scale built (2026-10-15, jgrpp 0ae7154). The engine's price table gives the table's figures at medium
    construction and vehicle costs: a road tile £100, a rail tile £150, a signal £100, a bus or truck stop £500, a
    road depot £2,000, a rail depot £3,000, the cheapest bridge and a tunnel £300 a tile at any length, the MPS Regal
    Bus £20,000 running £6,972 a year, the Kirby Paul Tank £150,000 running £99,988 a year and the coal truck £30,000.
    Other road vehicles, locomotives and wagons keep the base game's ratios to these three. A rail station's first
    platform costs £500 a tile with its rail and each further platform £5,000 whatever its length. A track that lines
    up with, or rebuilds, a platform the station has lengthens it at £500 a tile. A company starts with £250,000, all
    of it loan, may borrow up to £550,000 and pays 2%. The industry set pays the table's figures per unit over 30
    tiles, each cargo on its own time curve. Track and road upkeep fell to a tenth of the base game's. Vehicle windows
    show running costs a calendar year by default. A stranded day's fare, a 20 tile ride, is now £3.63 (£1.33 before the
    longer peep day), charged in 256ths of a pound, so the rescuer's half, £1.82, adds up instead of rounding to nothing.
    - Readings:
      - The table's figures are at medium costs, the difficulty's factor 1. Low and high costs still scale them by 3/4 and 9/8, and a new game's default stays low.
      - "Running £7,000 a year" is a calendar year at day length 28, the game's standard, so the bus runs at £250 a 74 by 365 tick year, which a calendar year at day length 1 shows.
      - "£250,000 cash" is the start loan, since the base game starts every company on its loan. Under the £550,000 ceiling the road trial and the train line together, £680,000, need income first, "perhaps not at once".
      - The bridge price is the wooden bridge's, which every bridge look shares ([bridges.md](bridges.md)), plus the rail or road on top.
      - The base game has no 5 t van and its coal truck holds 30 t, not 25, so the 30 seat bus sets the road vehicle prices and the coal truck the wagons'.
      - Cotton and wool count as farm produce, £20 a tonne, so a 500 kg bale of wool pays £10.
      - Aircraft and ships keep the base game's ratio to road vehicles until our own vehicle set: the Sampson U52 costs £116,665 and runs £39,200 a year, the MPS Passenger Ferry £74,285.
      - Station upkeep is the base game's, which this JGR charges only with infrastructure maintenance on, off by default, about £20 a month for a 2 by 4 station.
      - Prices the table leaves out keep the base game's, and so do the store set's placeholder fund costs, £15,625 to £62,500. A road waypoint keeps costing what a truck stop does, as JGR has it, now £500.
    - Measured with tools/moneytest at medium costs on a new 512 map in 1950: the road trial (60 tiles of road, 4
      truck stops, a depot, 4 MPS Mail Trucks) cost £88,494 and the train line (150 tiles of track, three 2 by 4
      stations at £7,000 each before clearing, 10 signals, a depot, two trains of four coal trucks) £592,820. A mail
      truck carrying 22 bags one way over 56 tiles made 57 round trips in 6 months and earned £14,200 a year against
      its £19,167 price and £6,916 running. A train of four mail vans over 158 tiles earned £102,000 a year against
      £122,000 of running and repairs, since a mail van pays a third of a coal truck.
      - The table's own vehicles at 30 tiles, from the measured trip times: a 5 t van of food makes about 240 loads a
        year, £24,000, so its price is 0.8 years of income and its running 0.29 of it. The bus makes about 270 round
        trips, £33,700 full both ways, 0.6 and 0.21. A train of four coal trucks, 120 t, makes about 260 loads,
        £312,000, 0.87 and 0.32.
      - A town's income: Pradingtown, 3,794 residents on the standard save, wants 122 rides and 104 bags of mail a
        day, £556 a peep day over 30 tiles and about £26,700 a year if all are carried, work for one bus and one mail
        van. The standard save's towns want about 9,100 rides a day, about £870,000 a year over 30 tiles. Freight
        demand there is near zero, since 678 residents live past their founding sizes.
      - The standard save's AIs at the new prices over the first three months of 1971: ChooChoo's 20 trains earned
        £91,000 against £1,036,000 of running, MogulAI's road vehicles £158,000 against £61,000, RoadRunner's 86
        £50,000 against £134,000, and trAIns's 3 trains nothing against £167,000. Their fleets were sized for the old
        pay, when a passenger paid £11.61 over 30 tiles where it now pays £2.
    - Tested: tools/moneytest/check.py passes on start money, every table price, every bridge look at 3 and 10 tiles,
      the bus's and locomotive's running costs, rail stations priced as the rule says (a new 1 by 4 £2,000, a platform
      beside it £5,000, 2 tile tracks lined up after and before it £1,000 each, a 3 tile one lined up with the second
      £1,500, a distant join £5,000, a new 2 by 6 £8,000 estimated and built, a 2 by 3 along the other axis £6,500 and
      a 2 tile track lined up with that £1,000, each plus the base game's clearing), a beam bridge of 5 tiles and a suspension of 12
      and tunnels of 2 and 6 that cost £450 more a tile with their rail, the bus, locomotive and wagon prices, the
      cargo pay, both totals and the vehicles' round trips. In the GUI the purchase list reads "Cost: £20,000" and
      "Running Cost: £6,972/year" for the bus and £150,000 and £99,988/year for the Kirby Paul Tank, the finances
      window "Maximum Loan: £550,000", and the cargo payment graph's top line pays £133 for 10 t of cotton over 20
      tiles, all within their windows. The standing regression run passed: 16 months of sync test, in which ChooChoo
      went bankrupt and a new company took its place with no desync, 6 months of play, and the bench at 3.77 s against
      3.08 s for stock JGR.
    - Known:
      - The base game's vehicles are not the table's. Its 20 t trucks earn two to four times the 5 t van at the van's
        price, so they pay for themselves in a quarter to half a year, and a passenger train of four 40 seat carriages
        earns about half of what its running and price want, since a carriage pays a third of a coal truck. Our own
        vehicle set sizes vehicles for the table (Demand model).
      - JGR's repairs, on by default, charge 1% of a vehicle's price for each breakdown at its next service. At day length 28 with the default service intervals they add about 44% to a road vehicle's running costs and 28% to a train's. Vehicle wear replaces breakdowns and repairs (below).
      - Income rounds down to whole pounds per cargo packet, so a lone passenger over 14 tiles earns nothing. Peep packets merge by trip, so a load loses under £1.
      - A script reads one tile of a first platform as the rail station price, so an AI that multiplies it by the tiles prices a 2 by 4 station at £4,000 where it costs £7,000.
      - The user's openttd.cfg keeps a £300,000 loan ceiling, low costs and running costs a 74 by 365 tick year, so a new game from it shows other figures until those settings change. The test saves were built at low costs, so their prices read three quarters of the table.
  - Money test on our sets (2026-10-22, main 2389b4e): tools/moneytest loads the road vehicle and train sets and
    builds the road trial from 4 box trucks and the train line from 2 Gravitas with 4 hoppers each, on the same 512
    map at medium costs from 1950, run 6 months on jgrpp caa1b1d. Decided (user, 2026-10-22): the start money and loan
    stay £250,000 at start and a £550,000 ceiling, since both trials fit under the ceiling.
    - Measured: the road trial cost £37,994, of which its road, 4 stops and depot £11,330 and its 4 box trucks
      £26,664. The train line cost £456,064, of which its track, three 2 by 4 stations, 10 signals and depot £52,820
      and its 2 trains £403,244. Together £494,058, so both fit under the £550,000 ceiling at once with £55,942 to
      spare, where the table's £680,000 did not. As the AI reads them, a box truck costs £6,666 and runs £6,608 a
      year, a Gravita £160,714 and £19,264, a hopper £10,227 and £1,148, and a train with its 4 hoppers £201,622 and
      £23,884, each within half a factor step of figures.py.
    - Round trips: a box truck with 30 crates of goods over 56 tiles took 2,952 ticks, 84 in 6 months, 256 loads a year. The train with 100 t of coal over 158 tiles took 7,216 ticks, 34 in 6 months, 105 loads a year. Each goes back empty.
    - A year's pay against running: a box truck £57,300 against £6,636, its running 12% of its pay. The train £552,000
      against £23,884, 4%. The table's shape, a vehicle's running a third of its full-load pay, no longer holds, since
      prices now follow class and size (Vehicle set, Draft figures, 2026-10-20).
    - Defaults unless the user objects: the trucks carry goods and the train coal, the box truck's and hopper's own
      cargo, since no train carries mail (TODO.md discuss: mail by rail). No stop takes them, since this map's towns
      in 1950 (450 to 866 residents) take too few goods for a stop and every industry closes its intake when its stock is
      full. Each load ends as a transfer, so a year's pay is the cargo's pay from the game's rates for the measured
      trip, and the transfer credits match 75% of it, the feeder share, within 5%. The second train is bought, priced
      and sold, since the single track holds one train and the station cases need the money. The AI builds on the
      Gravita's rail type, since the set's electric engines make electrified rail, at £225 a tile, buildable from
      1950.
    - Passed again (2026-11-19, main bf3704b, jgrpp 9185b9a07c), with the drivers waived. The sets' running leaves out
      a typical year's fuel, which the game charges by distance ([../peeps-fuel.md](../peeps-fuel.md) Sets), so
      check.py holds the AI's figures to `figures.set_running`: a box truck £5,068 a year, a Gravita £6,944, a hopper
      £532. A passenger pays £4.17 over 30 tiles ([longer-peep-day.md](longer-peep-day.md)). Fuel comes off a
      vehicle's profit, so a credit is the profit plus the running and the fuel so far, the fuel from `peeps_fuel all`
      in the month log dated as the AI's report. With the faster vehicles a box truck makes 408 loads a year, paying
      £91,300 against £5,096 of running and £2,900 of fuel, and the train 174, £917,000 against £9,156 and £37,700.
  - Freight on call measured (2026-11-17), standing save, the 12 months from 2020-08 logged by `peeps_money lines`.
    PeepsAI's freight company, about 20 trucks on 10 lines, earned £11,529 on the play build (jgrpp 65d10e76b2, before
    the call) and £5,058 on jgrpp b5f6ee824e, against £119,356 and £151,140 of running. The second ran a few more
    trucks and the game's crew vans. A truck runs at about £6,000 a year, so the whole fleet earns what one or two of
    its trucks cost to run. The city company's buses and trams earned £2.0 million against £0.43 million of running on
    both builds. Freight stays small because only residents past their town's founding size need deliveries, 1,665 of
    220,000, and 89 towns wait for power that one power station feeds.
  - Everyone buys measured (2026-11-17), the same 12 months ([town-needs-everyone-buys.md](town-needs-everyone-buys.md)).
    PeepsAI's freight company earned £65,380 against £5,058 on the build before (jgrpp a5c0e3dcfd), with £143,797 and
    £151,140 of running. The buses and trams earned £2.74 million on both. The freight trucks still run nearly empty.
    On the year's last day they ran 12 of 239 departures, 0.1 to 1.3 t each. Each of the 10 lines links one producer,
    mostly an egg farm making 0.5 to 2 t a day, with 2 trucks. Its coal mine can make 256 t a day, and the one power
    station it feeds takes 72 t for its 2 towns. The map can fill far more trucks. Its towns now want 2,387 t of coal
    and about 700 t of food a peep day, and its mines and farms can make 11,000 t of coal and 1,200 t of farm produce
    and fish. A year of the whole map's coal and food, hauled 30 tiles, pays about £1.8 million, where before only
    1,665 residents' share needed hauling, under 1% of it.
  - Passenger pay by vehicle (2026-11-19). The same save ran from 2020-08 to 2022-02 on jgrpp c0680999ec. The figures
    come from `peeps_money lines`, which now lists each company's vehicles by front engine (jgrpp 5f14a36b74). Prices
    are the save's low costs, three quarters of the table. In 2021 the city company took £2.82 million of fares, ran
    at £410,000 and burned £664,000 of fuel. It kept £1.75 million, 64% of the £2.71 million its fleet cost new.
    - Its 55 big buses cost £24,250 each and run at £9,348 a year. The median bus kept £17,272 after running and fuel,
      so it earned its price back in 17 months. The best kept £96,619, its price in 3 months.
    - Its 5 four-car trams cost £276,000. The median kept £100,930, its price in 33 months, the best £185,122.
    - The link company's 15 coaches cost £25,125 and kept £7,223 at the median, 42 months. Its 3 ICE 3 trains cost £1.08
      million each and lost £87,416 at the median.
    - The freight company's trucks lost money, except one tipper semi that kept £9,079.
    - So the £2.82 million is 60 vehicles in the biggest towns, and a median bus takes well over a year to earn its
      price. A third off the fare puts the median bus at least 3 years from its price, and the coaches and trains lose
      more.
    - Fare kept, decided (user, 2026-11-19). The median bus takes 17 months to earn its price, close to the rule that
      a vehicle costs about a year of its full-load income. Closing the gap with freight is PeepsAI's job
      ([testing-ais.md](testing-ais.md) Catching up with the game).
    - The figures above are from before the sets' retime of 2026-12-03, which cut each road vehicle's running cost
      by its extra fuel and moved train, ship and plane prices
      ([vehicle-set-figures-and-money.md](vehicle-set-figures-and-money.md) Retimed).
