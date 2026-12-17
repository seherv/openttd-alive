# Daily figures (2026-10-11)

Decided (user, 2026-10-09, DESIGN.md Demand model, decided before the build, item 5): each window reads per peep day,
last month's total over the peep days the month held, with "a day" after the figure. Graphs keep their months. Last
month is the economy month the history holds, which in JGR ends a day after the calendar's, so in the standard save's
January 1971 it is November: 30 days, 3.92 peep days at day length 28.

Built 2026-10-11, the lines the rule settles:
- Industry window: "Production:" over lines such as "219 tonnes of coal a day (82% transported)" (Suntford Coal Mine,
  859 t in November). A mixed farm reads "0.8 tonnes of livestock a day", "0.1 tonne of eggs a day" and "0 bales of wool
  a day", and a month with no production "0.0 tonnes of bread a day (0% transported)", a tenths cargo keeping its
  decimal.
- Stock lines: a factory input with no delivery yet reads "Coal: no deliveries yet" (Trafingley Steel Mill, before "0 of
  200 in stock"), an empty main input "Iron Ore: no deliveries yet, others wait for it", and a shelf with no delivery or
  sale yet "Bread: no sales yet" (Nindham Grocery, before "0 of 0 in stock"). Shelves read cargo amounts in the player's
  units, not resident-days, as factory lines do, and since the last lines (below) they name the unit once after the
  room.
- Industry directory: "Aberninghall Iron Ore Mine 88 tonnes of iron ore a day (0% transported)", "Banbury Oil Wells 9,000 litres of oil a day (0% transported)". JGR's map hover tooltip reads the same, "219 tonnes of coal a day (82%)".
- Link graph tooltip: "68 passengers a day to be transported from Plardston Central to Wrenington Central (142% of
  capacity)" and "68 passengers a day to be transported back (292% of capacity)", with ctrl "Capacity:", "Usage:" and
  "Planned:" lines a day. The graph counts its figures per 30 days, so they read per peep day of 30 days.
- Production edit box (scenario editor, production cheat): "Change production at a full crew, now 2.5 tonnes of
  livestock a day", prefilled "2.5", taking a figure a day in the player's units, to a tenth for a tenths cargo. The
  production line shows what the crew made, so the title names the full crew's figure the box changes.
- Station list bars and the rating tooltip count a tenths cargo by the tonne or 1,000 litres, so 110 t of bread fills
  the bar as 110 t of coal does, and the tooltip reads its waiting count to a tenth, "Cargo waiting (on average per next
  stop): 0.0". Industry, town and station cargo graphs, and the delivered cargo graph by cargo, plot a tenths cargo in
  tonnes or 1,000 litres. The axis reads to a tenth when its step is under a unit, as a mixed farm's 0.7 t steps, goes
  by half units up to 10, and stays whole from there.

Built 2026-10-11 (jgrpp f6fa6a4), the three lines the user picked:
- Town window: "Passengers: 46 of 122 a day" and "Mail: 9 of 104 a day" (Pradingtown, 182 of 479 and 36 of 407 in
  November), carried of the most the town would send, in place of "Passengers last month: 182  max: 479". A town that
  sent nobody reads "Passengers: 0 of 0 a day" (Tronhill). A growth goal, which only a game script sets with our sets,
  reads the same way, with the unit named once after the goal, "Household Goods: 254 of 765 crates a day (still
  required)", and the panel widens for it.
- Station window: "Supply and local rating:" over "Coal: 214 tonnes a day / Outstanding (90%)" (Suntford Colliery),
  "Livestock: 0.3 tonnes a day / Excellent (80%)" (Lindston Farm), "Passengers: 49 passengers a day / Excellent (76%)"
  and "Mail: 5 bags a day / Excellent (82%)" (Bintborough Woods), each cargo in its own unit, short tons and gallons in
  imperial. The panel fits the widest daily supply shown yet at any rating band at 100%, in both views, so it keeps its
  width as figures move. 673,104 passengers a day widened it by 11 pixels, 1,245,256 tons of coal fit the default width.
- Stock lines: "Grain: 50.0 of 200.0 tonnes in stock" (Gunnway Bakery after 50 t, "55.1 of 220.5 tons" in short tons),
  "Iron Ore: 1,741 of 1,969 tonnes in stock, not accepting" (Trafingley Steel Mill), "Iron Ore: 0 of 552 tonnes in
  stock, others wait for it" (Keningwell Steel Mill), "Fuel: 40,000 of 0 litres in stock" (Nindham Petrol Station,
  "10,567 of 0 gallons"), "Medical Supplies: 30 of 0 crates in stock" (Nindham Clinic). A grocery's Milk shelf holds
  dairy, which counts by weight, so it reads "Milk: 3.1 of 0.0 tonnes in stock", not the litres of the pick's example.
