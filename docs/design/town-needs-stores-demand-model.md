# Town needs: stores as industries, demand model and first slices

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Demand model (user, 2026-10-09): real amounts, for what a person uses and what a producer makes, times one game
  factor tied to the game's time scale. Small flows are fine as long as moving them takes care: a farm making 1,000 L
  of milk a day is one small truck to the next town, and even small needs keep many vehicles busy. Today's food rates
  are 95 to 190 times real. Decided (user, 2026-10-09): every window counts per day, industry production too, since
  the game puts more weight on days. Petrol stations sell to residents, for heating and machines. Vehicles will come
  from our own vehicle set, with prices, sizes and speeds made for this model, so today's vehicles do not bound the
  factor. Towns will need building materials and power, perhaps to grow. The factor and every rate go to session
  openttd-alive-5d, which works on ideas and numbers only.
  - Agreed numbers (user, 2026-10-09). The factor only sets how many vehicles move: both sides scale with it, so a
    farm feeds the same number of people at any factor, and the map's balance does not change. Any factor above 1
    hides in one shown number, per head use (a person drinking 2 L of milk a day), producer size (a farm of 1,500
    cows), or the word day (a day's figure that is a week's). Directions: A, factor 1, real use per head and real
    producers at the upper end of real sizes, so every figure reads right down to one person. B, factor 8, about the
    7.6 calendar days a peep day holds at day length 28, so a day's trade is a week's and yearly totals come out real,
    with 8 times the vehicles of A and vanilla sizes fitting, but a town of 3,000 drinks 7,000 L of milk a day.
    Today's scale is factor 100 to 200. The user picked A, since figures that keep their meaning was the reason for
    the model, and what stood against A, unit size and vehicle size, has cheap fixes.
    - Units: food, grain, soy, livestock, raw milk, fuel, goods crates and medicine count in 100 kg or 100 L, so a
      shop's day of each is a few whole units and the stock and intake rules keep working on whole units. Coal, ore,
      sand, wood, oil, chemicals, metal, glass, plastics, rubber, textiles, cotton and wool stay in tonnes or 1,000 L.
      NML's `capacity_multiplier` (x10) with our own unit strings does it in the industry set alone: a vanilla 20 t
      truck holds 200 units, still 20 t. A vanilla vehicle whose default cargo is one of ours skips the multiplier
      (the goods truck with household goods), which the own vehicle set ends.
    - Use per head per day: bread 250 g, dairy 300 mL as milk, protein 200 g (meat, eggs, bugos or fish, any mix),
      vegetables 400 g, fuel 1 L for heating and machines (perhaps 1.5 L in winter and 0.5 L in summer), clothes 40 g,
      furniture 50 g, household goods 100 g, medical supplies 5 g. A town of 3,000 takes 3.5 t of food a day, a 5 t
      load every day and a half, a city of 10,000 11.5 t, a load of each food a day, and the whole 1024 map with
      450,000 residents 520 t, 26 truck loads in 7 minutes of play. Only growth past the founding size needs delivery,
      so a map's first year moves about a third of that. Since 2026-11-17 every resident buys
      ([town-needs-everyone-buys.md](town-needs-everyone-buys.md)). For the open items: power 4 kg of coal a day per head (10
      kWh), and a home takes 1 t of metal, 4 t of wood and 100 kg of glass per resident housed, so building freight
      follows growth. At the measured 5% a month that growth runs about 100 times a real town's, so building makes the
      heavy chains the big freight, as in life.
    - Producers per day, upper real sizes: arable farm 5 t grain and 2 t soy (300 ha), dairy farm 5,000 L (200 cows),
      mixed farm 2 t livestock, 500 kg eggs (10,000 hens) and 50 kg wool, greenhouse 5 t (4 ha of tunnels), fishing
      grounds 3 t, cotton farm 2 t, oil wells 20,000 L (120 barrels), coal mine 500 t, iron ore mine 500 t, sand pit
      300 t, forest 100 t. So a dairy farm feeds 16,000 people's milk, an arable farm 20,000's bread, a mixed farm
      8,000's protein, a greenhouse 12,000's vegetables, a fishing ground 15,000's protein and oil wells 15,000's
      fuel. A vehicle sized to its producer fills within a day. Processing types have no size and turn what they get:
      abattoir 1 t livestock to 600 kg meat (today 1 t), bug farm 1 t grain to 600 kg bugos (today 1 t), steel mill 1
      t ore to 600 kg metal (today 1 t), the rest as today. Production runs per peep day with a carry.
    - Balance on a 1024 map at normal density (880 industries split by map weight) with 450,000 residents, supply over use: bread 2, milk 1.7, protein 3, vegetables 1.3, fuel 1.2, coal 10, which power and building spend.
    - Stock: a store holds 7 days of its shoppers' use per food (a grocery for 1,500 holds 26 units of bread, 31 of dairy, 21 of protein and 42 of vegetables) and perishables keep 7 days, so a 5 t van unloads whole. Today's 3 shelf days were tuned at today's scale.
    - Jobs by type from real plants of these sizes, in place of 2 per rate unit: arable farm 5, dairy farm 6, mixed farm
      8, greenhouse 20, fishing grounds 12 (3 boat crew since [sea-industries.md](sea-industries.md) step 1), cotton
      farm 6, oil wells 10, coal mine 120, iron ore mine 120, sand pit 20, sand bank 4 (one dredger's crew,
      [sea-industries.md](sea-industries.md) step 2), forest 15, bakery 25, dairy 20, abattoir 40,
      bug farm 15, refinery 100, power station 60, steel mill 300, glass works 60, textile mill 80, plastics plant 50,
      clothing factory 120, furniture factory 60, household goods factory 100, pharma lab 80. Turnout and contractors as
      today.
    - Vehicles: the smallest food vehicles carry 2 to 5 t or 2,000 to 5,000 L, wagons 25 t, so a 4 wagon train carries a city of 10,000's food for a day. Vanilla's 20 t trucks fit as they are.
    - Decided before the build (user, 2026-10-09), the agent's five questions:
      1. Units read in tenths. The engine reads a cargo with a x10 capacity multiplier and tonne or litre units in
         tenths, "2.6 t of bread", "3,100 litres of milk", in the player's units, one branch in the cargo formatting.
         NewGRF strings print no decimals, so the set alone would show 26 units of bread as 26 tonnes.
      2. Original vehicles carry their rated mass. The game multiplies capacity against a vehicle's own default cargo and never on ships, so goods trucks, grain hoppers, livestock vans and every ship would carry x10 cargo at a tenth of its mass. The engine multiplies original vehicles against 1.
      3. JGR's industry cargo scale setting and its mode go. A run made its rate times the scale, so with mode 1 a full crew made 61.9 times its rate a peep day, a dairy farm 866,000 L against the table's 5,000. Every producer makes the table's amount a peep day, as each run's share with a carry.
      4. Stores with no shopping trip yet (petrol and service stations, village shops for fuel, general and department
         stores, clinics and hospitals) each keep a shelf per cargo with the 7-day stock and intake, drained once a peep
         day by the town's residents past the founding size at the table's use, split over the town's stores of that
         kind. No effect on needs or growth until their trips are designed.
      5. Each window reads per peep day, last month's total over the peep days the month held, with "a day" after the
         figure, as in "Production: 5,000 litres of milk a day (56% transported)": the industry window, the industry
         directory, the town window's cargo lines, the station window's supply and the link graph tooltip. Graphs keep
         their months. A REDESIGN.md pass comes first.
      - Readings the build takes unless told otherwise: a primary's jobs move with its production rate from the
        table's figure, and a factory's are its type's figure whatever it gets. Store shelves keep perishables 7 days,
        and factory input still spoils at 3. A grocery's room is 7 days of the larger of its deliveries and sales. The
        grocery window shows shelves in cargo amounts. A factory whose units change keeps today's mass ratio, so a
        refinery makes 7.5 units of fuel from 1,000 L of oil and a clothing factory 5 units of clothes from a tonne of
        textiles.
  - Slice 1, units, built (2026-10-11, jgrpp 9947e99). The set gives bread, dairy, meat, eggs, bugos, fish,
    vegetables, soy, grain, livestock, raw milk, fuel, household goods, clothes, furniture and medicine a x10 capacity
    multiplier, a tenth of the old price a unit (a fifth for crates, now 100 kg) and a weight per 10 units. Farms,
    greenhouses and fishing grounds make 10 times the units a run, and factories keep their mass ratios. The engine
    shows such a cargo in tonnes or litres to a tenth in every amount text, in the player's units ("40.7 tons of
    bread", "5,548 gallons of milk"), and crates stay whole. An original vehicle scales capacity and load amount by
    the cargo's multiplier over the base game's, ships too, so a goods truck carries 7.0 t of bread or 70 crates of
    household goods, a Yate cargo ship 160.0 t of bread and an oil tanker 21,000 litres of milk, as heavy as before.
    Crews count jobs and paces, and station ratings waiting cargo, by the tonne as before. A grocery's shelf takes the
    same resident-days from 30 t of bread as before, 25,800 against 25,809.
    - Readings: multiplying "against 1" reads as against the base game's multiplier, which is 1 for every cargo but
      passengers (4), mail and goods (2), so buses and mail vans keep their capacity and a goods truck's 14 crates of
      500 kg become 70 of 100 kg. The base game never multiplies on ships, so a ship multiplies against its refit
      cargo's base multiplier. Livestock moves from head (187.5 kg) to tonnes: a mixed farm's 13 head a run become 13
      t paying the same, the abattoir keeps 1 t to 1 t as "today 1 t" above reads, and a livestock van carries 25 t
      where its 25 head weighed 4.7 t. Station ratings count a tenths cargo's waiting units by ten, so 110 t of bread
      waiting rates 30 points better than it would by units, as 110 t of coal does. The payment graph pays for 100
      units of a tenths cargo, so its line still reads per 10 t. The industry window's stock lines show tenths with no
      unit.
    - Known, until slice 2 replaces production: a producer's rate is a byte, so a farm at 140 can grow under 2 times
      by smooth economy steps where 14 grew 18 times, and an industry tile hands a station at most 25.5 t a tile loop,
      which the user's cargo scale mode 1 outruns. Until slice 4: station supply lines, the rating tooltip's waiting
      count, the station list's bars and the cargo graphs read raw units. Also: one unit reads "0.1 tonne", a cargo
      ship carries 800 crates of household goods but 1,600 of clothes since the base game's capacity keeps goods'
      half-tonne crate, stock lines read tonnes in imperial too, the company score's delivered cargo counts these
      cargos ten times, a vehicle set reading cargo weight (variable 47) gets it per 10 units, and the 16-bit stock
      caps a tenths cargo's warehouse at 4,915 t, which binds above 614 t a peep day. Stock JGR's payment graph shows
      the station cargo title. The set's version 3 refuses older saves, so `tools/testbase/ai4sets.sav` was rebuilt.
  - Slice 2, amounts, built (2026-10-11, jgrpp e03bf01). JGR's industry cargo scale setting, its mode and the old
    factor are gone with every reader. Every primary in the set starts at rate 16, and each produced cargo makes its
    table amount a peep day at its type's starting rate, and moves in proportion as the rate moves. Each production
    run makes its share of that day times the crew's output, and carries the part of a unit left over to the next run.
    Abattoirs, bug farms and steel mills turn 1 t into 600 kg. A grocery's shelf counts food by the use per head and
    keeps perishables 7 days, and factory input still spoils at 3. Jobs come from the type table: a primary's follow
    its rates from the starting ones, a factory's stay at the figure. Save version 27 drops the delivery trend and the
    shrink delay jobs no longer need. Measured on the rebuilt standard save at day length 28 over 12 months:
    - Production: each producer cargo made what its producers' rates and crews' output call for, within 10% each month
      and 1 to 2% over the year, which the months' 28 to 31 days account for. A mixed farm's 10 kg of wool a day
      reaches the station in whole tonnes, so wool swings from month to month. After the save's 20 unserved years the
      producers' mean rate is 9 to 11 of 16, coal 15, so at their rates they make 55% (wood and eggs) to 95% (coal) of
      the table by the year's end, and their crews work 25% (fishing grounds) to 64% (vegetables) of that, since a
      crew nobody turns up for runs on contractors at a quarter. Smooth economy moved the mean rates at most 5% in the
      year: grain 10.1 to 9.7, milk 9.4 to 9.3, coal 15.4 to 15.2.
    - Jobs: every factory type at its figure. Primaries follow their rates: arable farms a mean 3.1 (figure 5, mean rate 9.7), coal mines 114 (120, 15.2), iron ore mines 77 (120, 10.3), from 1 to 368 between the lowest and highest rates.
    - Balance, supply at the producers' rates over all 277,000 residents' use: bread 1.88, milk 1.33, protein 2.99,
      vegetables 1.53, and at their crews' output 0.59, 0.41, 0.84, 0.98. No AI carries food, so none of the 380
      groceries held food all year, and only 275 to 736 residents live above the founding sizes, whose use is 0.1 to
      0.3 t a food a day.
    - Shelves: 3 t each of bread, dairy, meat and vegetables fed once to each grocery of a town of 3,621 with half its
      residents made shoppers fill 12,000, 10,000, 15,000 and 7,500 resident-days, the use per head exactly. By day 4,
      7 of the 8 shelves had closed their intakes, since 7 days of the delivery pace fall short of the load. Milk, meat
      and vegetables spoil on day 7, and by day 16 one grocery sold its bread and turns grey.
    - Break inputs: a farm set to rate 1 makes 312 g of grain a peep day with 1 job and closes at the next smooth
      economy step, as vanilla closes any industry at rate 1. At 255 it makes 79.7 t of grain and 31.9 t of soy with
      80 jobs, and with contractors at a quarter it made 895 to 1,137 units a month, February the least, against about
      1,100 expected. Three steel mills fed 60,000 t at once closed their intakes at once, their work pace rises with the
      delivery to 15,000 t a day, they work most of the stock off within 16 peep days at 10,000 units of steel a
      month, and the intakes reopen below half the warehouse. At day length 1 a peep day's production matches its crews'
      output (grain 1.195 t made against 1.204), but a month holds a seventh of a peep day.
    - Readings: rate 16 at the start lets smooth economy steps show in full, from a sixteenth to 16 times the table,
      and keeps the vanilla start spread of half to 1.5 times, so the table is the type's average. A primary's jobs
      weigh its cargos by mass. Grain turns into bugos at 600 kg a tonne. A factory keeps pace with 25 t
      a day however little it gets, a wagon's load, where the old base pace followed the cargo scale. "Contractors as
      today" reads as contractors working a quarter of the shifts nobody worked, counted as a share of a shift rather
      than in whole heads, since with crews of 1 to 7 jobs one whole contractor ran a 1-job farm at full output with
      nobody else there. The set's `min_cargo_distr` is 0, so a station gets every whole unit, where the 5 the
      industries took from their vanilla substitute held a mixed farm's wool for months. The industry set test runs at
      day length 28, since at day length 1 a farm makes 0.7 t a month.
    - Known: at their crews' output the map's food supply falls short of its use, milk at 0.41 and vegetables at 0.98,
      so the balance holds only at the producers' rates. At day length 1 a farm makes 0.7 t a month, so the standard
      save's AIs built no food line in their 20 years. The production edit box, in the scenario editor or with the
      production cheat, takes cargo units a month at a full crew and converts them back to a rate, so a tenths cargo
      reads ten times its tonnes, and languages other than English keep the old title that asks for a multiple of 8.
      Windows read monthly totals until slice 4.

## Checkpoint: numbers that read wrong

numbers that read wrong (user, first play test, 2026-10-09). The user saw about 5,000 t of dairy go into one café and
wants to go over figures that make no sense. Known causes so far: at day length 28 with cargo scaled by day length, a
game month holds 28 times vanilla's cargo, and the food model counts resident-days while the windows show tonnes and
litres. Also a new route took about 10 minutes to carry dairy: the plan had to see the truck's link, then the train had
to load fresh dairy at the dairy. Food amounts and units moved to the demand model line. Since slice 2 (jgrpp e03bf01)
every primary starts at rate 16 and makes the table amount times rate/16, so smooth economy can grow a well-served
arable farm to 16 times the table's upper real size, 80 t of grain a day, where the table meant its figures as the top
of real sizes. My view: watch it in play first, and cap growth near the table only if big farms read wrong. Next:
collect other figures the user finds wrong.
