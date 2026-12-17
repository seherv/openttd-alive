# Town needs: stores as industries, other stores and daily figures

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Slice 3, other stores, built (2026-10-11, jgrpp 7ed26de). Every petrol and service station and village shop keeps
  a fuel shelf, every general and department store one each for clothes, furniture and household goods, and every
  clinic and hospital one for medicine, when the store's tiles take that cargo. A shelf counts resident-days by the
  table's use per head and keeps the grocery's room and intake: 7 days of the larger of its delivery and sales pace,
  closed when tomorrow's delivery would not fit after the day's sales, open again at half. Once a peep day, at the
  town's home step, the town's residents past its founding size use each ware, split evenly over the town's stores
  that keep it. The set makes medicine refrigerated, so it spoils after 7 days as perishable food does. Nothing else
  reads the shelves: no grey, People news, cause row, need or growth. An intake opening or closing sends the station owner the usual
  acceptance item, one a store however many of its intakes opened or closed, and cargodist weights the store as a taker by the
  shelf's fill, as for groceries. The industry window lists each shelf as a grocery's, as in "Fuel: 19,626 of 39,375
  in stock". Save version 28 adds the shelves, and an older save's stores start empty.
  Measured on the standard save at day length 28 over 6 months, fed through peeps_feed and one plane line:
  - Use: Pradingtown, 3,820 residents with its founding size set to half, uses 1,910 resident-days of each ware a
    day. Its 3 fuel sellers (two petrol stations and a village shop) took 636.7 L a day each, its 2 general stores
    955 resident-days of each of their wares, and its 2 clinics 955. Clearing one general store in month 4 moved all
    1,910 to the other, and clearing a petrol station in another run split fuel 955 a day over the 2 left.
    Honningstone at its founding size used nothing for 4 months, then grew 91 residents past it and took 91 a day.
  - Shelves: 3,000 L of fuel to each seller, 4.7 days of use, ran out on day 5 with the intakes open. 300 kg of
    clothes to each general store, 7.9 days, left the intakes open. Another 300 kg on day 4 made 11.7 days against a
    room of 5.8, so both intakes closed that day, refused the next load and opened by day 12 below half the room. After
    a third load the room had grown with the pace to 8.2 days, and 7.6 days in stock stayed open. 100 kg of
    furniture, 2.1 days, ran out every month with the intake open. 100 kg of medicine, 20.9 days, closed the intake on the
    first day and spoiled on day 7.
  - Real path: a plane line carried a refinery's fuel to Ganingwell Ridge's petrol station, 19,364 L on the shelf by
    month 2, 53 days of its 362 shoppers' use. The intake closed in month 3 at 18,030 L, the airport stopped taking
    fuel, the planes kept the rest aboard, and the shelf fell by sales alone. A village shop's fuel and bread
    shelves run apart, each with its own intake, and fuel never turns it grey. A town without a kind's store uses none
    of that ware, and peeps_feed finds no store for it. The standard save holds 798 ware shelves.
  - Readings: the shelves keep a record of their own beside the groceries', since the shopping search, the growth
    wait, the grey test and the Shops news read every grocery record as a grocery. Each store's share is its even
    part of the town's use, and a store short of its share sells what it has, the rest going unsold rather than to
    the town's other stores. Fuel stays a flat 1 L a head, with the winter and summer amounts open.
  - Known: in a town at its founding size nobody uses the wares, so a served store's intake closes after about 6 days
    of deliveries and, with nothing sold and the pace frozen, stays closed until the town grows past its founding
    size. A load far above the pace closes the intake with the pace frozen, so the room stays at 7 days of that pace
    and the intake stays closed until sales bring the stock under half of it. Ganingwell Ridge's 18,000 L stayed closed 4
    months at 265 L a day. The window and peeps_wares show stock in resident-days until slice 4, so 100 kg of
    medicine reads 20,000.
- Slice 4, daily figures, the lines the rule settles built (2026-10-11, jgrpp 0f4ece6, REDESIGN.md Daily figures).
  The industry window's production lines, the industry directory, JGR's map hover tooltip and the link graph tooltip
  read per peep day, a month's total over the peep days that month held, rounded, with "a day" after the figure,
  under the title "Production:". JGR's minute and production interval titles for them go. Last month is the economy
  month the history holds, and the link graph's figures, counted per 30 days, read per peep day of 30 days. A
  factory input with no delivery yet reads "Coal: no deliveries yet", and a shelf with no delivery or sale "Bread:
  no sales yet". Shelves read cargo amounts in the player's units, and every stock and shelf figure a tenths cargo
  to a tenth. The production edit box takes a full crew's figure a day in the player's units, names it in its title
  and starts from it with no digit group separators, since a typed comma would cut the figure. The station list's
  bars and the rating tooltip's waiting count read a tenths cargo by the tonne or 1,000 L, the tooltip to a tenth,
  and the industry, town and station cargo graphs and the delivered cargo graph by cargo plot it in tonnes or 1,000
  L, the axis to a tenth under a unit's step, by half units up to 10 and whole from there. No save change: a stock or shelf
  pace never falls back to 0 once above it, so it tells whether a delivery or sale ever came. Measured on the standard save:
  - Figures: in January 1971 at day length 28, economy time is a day behind the calendar, so last month is November,
    30 days, 3.92 peep days. Suntford Coal Mine's 859 t read 219 t a day, a mixed farm 0.8 t of livestock, 0.1 t of
    eggs and 0 bales of wool. Over 3 months Granway-on-sea Coal Mine read 149, 149 and 147 t a day. At day length 1
    a month holds 0.13 to 0.145 peep days, so a figure moves in steps of about 7 units a day: over 6 months the same
    mine read 145, 145, 152, 136 and 152 t, the farm's livestock 0.7 or 0.8 t, and its eggs 0.0 t in 4 months of 5
    and 0.7 t in the other. The month after a day length change reads that month's total over the new length, 4,178
    t of coal a day.
  - Stock and shelves: Trafingley Steel Mill reads "Coal: no deliveries yet" and "Iron Ore: 1,741 of 1,969 in stock,
    not accepting", Nindham Grocery "Bread: no sales yet" until fed. Gunnway Bakery after 5 t of grain reads "Grain:
    50.0 of 200.0 in stock", in short tons "55.1 of 220.5". Nindham Petrol Station after 40,000 L reads "Fuel:
    40,000 of 0", 10,567 in US gallons.
  - Edit box: Drudhattan Mixed Farm's livestock at rate 20 opened with "now 2.5 tonnes of livestock a day" and
    "2.5". Typing 7.5 reopened at 7.5, and 99,999,999,999 stopped at rate 255, 31.9 t. Sonfingbridge Oil Wells
    opened at "11000" litres, and 30000 reopened at 30000. As in vanilla, the edit rewrites last month's figure to
    the full crew's, so the line read 31.9 t until the month ended.
  - Widths: with the production cheat's arrows the farm's livestock line was cut at "(0% transpo...", so the panel now fits the widest daily figure it has shown, all nines and at least 999 units, at 100% transported.
  - Readings: "a food a grocery has never sold" reads as a shelf that never had a delivery or a sale, since the
    decision replaces "0 of 0 in stock" and a fed shelf with no sale yet has stock to show. The rating tooltip
    counts metric tonnes or 1,000 L whatever the player's units, the measure the rating's thresholds use. A graph
    with any tenths cargo counts every cargo in tenths, so its lines share one axis.
  - Known: a shelf fed before its first sale reads "3.0 of 0.0" until the next peep midnight sets its room. The link
    tooltip's "Average travel time: 1 day" counts game days beside figures a peep day, which the one clock line in
    TODO.md covers. At day length 1 small figures step by about 7 units a day. The month after a day length change
    divides its total by the new length's peep days, and an edited industry's line reads off too after the scenario
    editor moves the date to a month of another length. Other languages fall back to English for every changed line.
  - The last lines built (2026-10-11, jgrpp f6fa6a4): the town window's cargo lines read carried of the most a day,
    "Passengers: 46 of 122 a day", the station window's rows read each cargo's supply a day in its own unit under
    "Supply and local rating:", and stock lines name the unit once after the room. This completes the demand model
    build. Measured on the standard save: Pradingtown's 182 of 479 passengers and 36 of 407 bags in November read 46
    of 122 and 9 of 104 a day, Suntford Colliery's 838 t per 30 days 214 t a day. At day length 1, March held 0.131
    peep days, and Pradingtown read 15 of 15 passengers and 252 of 2,882 bags a day, Suntford 200 t. The passenger
    and mail lines stand bare as picked. A game script's growth goal takes the same shape with the unit once after
    the goal, as stock lines do, since a goal can name any cargo. It still decides on the month's totals. While a
    goal is short, the delivery rounds down and the goal up, so a line still required never reads two equal figures.
    A station row names a counted cargo's own unit, "49 passengers a day". The Milk shelf holds dairy, which counts
    by weight, so it reads tonnes. Known: houses make about as much mail a game month at any day length, so at day
    length 1 a town's mail reads about 28 times its day length 28 figure a day. Only a game script shows growth
    lines, since no cargo of our sets has a food or water effect.
