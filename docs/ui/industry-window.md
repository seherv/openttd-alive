# Industry window (2026-10-06)

The vanilla industry window keeps its shape. Picked: a summary line with a cause row, over a full breakdown or a Workers window.

The window opens as wide as the rows it shows, and widens when a row grows. It kept room for the longest text each row
could ever show until the user asked why its right half was empty (2026-12-16).

- One workers line under Production level, "Workers: 44 of 48   31 local, 9 commute, 4 contractors". Turnout against jobs first, the split after it at a fixed offset.
- One reserved cause row under it, indented, "4 open, no route from Lenford", the biggest reason jobs stay open. Empty while every job is filled.
- The stock goes into the Requires lines, one number per input against the warehouse (user, 2026-10-06), "Iron ore: 180 of 400 in stock". A closed intake adds "not accepting" to its line, and an empty main input adds "others wait for it". Spoilage shows nowhere here, it reads from the stock falling.
- Commuter origins, contractor history and spoilage have no window. The console has them. Where a town's people work shows in the destination view ([missed-rides.md](missed-rides.md)).
- Built 2026-10-06: the workers line and the cause row, under the production lines since Production level shows only
  with the cheat. The line counts working contractors only, so a contractor who stays on after workers come never makes
  the split add up past the jobs. The split starts at a fixed spot, past the widest workers figure the job count's
  digits allow, so it stays put as the turnout changes. The panel widens to keep the line whole. Cause
  rows: "N open, no passenger stop here", "N open, no passenger line here", "N open, no ride in by shift start" and "N open, too few workers in reach", then
  "N people missed their ride" or "N people didn't come to work today" and "N hired, not started yet" for hired workers.
  Built 2026-10-07 (jgrpp 389f896): the stock lines, one per input of
  a factory that keeps stock. An industry whose set runs its own
  production keeps the vanilla lines.
- Built 2026-10-09 (jgrpp 070740b): a grocery, now an industry, shows its four shelves in the same stock lines, one per
  food at the first cargo of that food, in resident-days, as in "Bread: 860 of 2,400 in stock", with "not accepting"
  while its intake is closed. The room is 8 days of the larger of its average and its last day's sales, so a grocery that
  has sold nothing reads "0 of 0", as a factory's line does before its first deliveries.
- Decided (user, 2026-10-09, in the demand model build): a food a grocery has never sold reads "Bread: no sales yet", and a factory input never delivered reads "Iron ore: no deliveries yet", in place of "0 of 0 in stock".
- Built 2026-10-15 (jgrpp e14639b, user, 2026-10-15, DESIGN.md Building materials and power): a power station lists
  under its Requires lines a "Powers:" row over one row per town that wanted its coal at the last pass, at most 3,
  nearest first, each with the coal it burned there and that coal's share of the town's need, "Wrenningwell: 3.3 t a
  day, 100% of its need", then "and 3 other towns". A station out of coal lists its towns at "0 t a day, 0%", and one no
  town wants coal of reads "Powers: no town".
- Built 2026-10-16 (jgrpp 5f51e46, DESIGN.md Building materials and power, shelf room): a shelf's room is 7 days of its
  town's use, rounded up to a whole unit as deliveries round it, so a shelf no longer reads "of 0". Pradingtown Grocery
  reads "Bread: 2.3 of 2.3 tonnes in stock", and Honningstone Grocery, at its founding size, "Bread: 0.1 of 0.1 tonne in
  stock, not accepting". A factory input or power station the day's work leaves full reads "not accepting" at its room,
  "Coal: 2 of 2 tonnes in stock, not accepting" (Trathill Power Station). A shelf with its intake closed shows its figures
  even before its first sale, in place of "no sales yet".
- Built 2026-10-16 (jgrpp 71170f5, DESIGN.md Building materials and power, Builders' yard): a builders' yard lists wood,
  steel and glass in the stock lines in tonnes. A material its town's oldest building site lacks reads "Wood: 17 of 368
  tonnes in stock, homes wait for it" (Plardston), or before its first delivery "Steel: no deliveries yet, homes wait
  for it" (Ganingwell Ridge), else "Steel: 92 of 92 tonnes in stock" as any shelf. "not accepting" wins while its intake
  is closed.
- Built 2026-11-16 (jgrpp 01ca895e02, 176424572a, DESIGN.md Industry orders): a factory's input line adds what arrives a day
  against its need, "Soybeans: 160,100 of 544,000 kg in stock, gets 11,000 of 78,000 kg a day" (the Fuenteautillos
  dairy), and with no need "gets 50,000 kg a day, none needed". Before its first delivery it reads "no deliveries yet,
  needs 68,000 kg a day". An input a stop switched off reads "switched off at Central lechera de Fuenteautillos" in place
  of the daily figures. "not accepting" and "others wait for it" still win. Store shelves keep their lines.

## Recipe strip (picked and built 2026-12-16)

A strip of cargo icons above the rows, the size of theirs, shows by picture what the industry runs on (user,
2026-12-16). It is in the industry window and in the window that funds a new industry.

- A slash joins cargos that replace each other, and they share one slot. A plus joins slots. A solid slot is needed, a
  dashed slot only adds, and an arrow points to what comes out. An industry that takes and makes nothing has no strip.
- No industry needs two cargos at once. Any one will do at a dairy, textile mill and bugo farm, and for a platform's food.
  A steel mill and the clothing, furniture, household goods and pharma plants run on their first input alone, and the
  others only add. A platform's fuel only adds too.
- Fish farm feed, grain or slop, is one dashed slot, since the farm makes half its fish with none.
- A store has a slot per shelf. Meat, eggs, bugos and fish share the Protein shelf, so its row shows all four icons. A
  restaurant cooks each food, so there every food has its own slot. A café picks one of the four as it is built.
- Pointing at a slot says it in words, "Needs any one of: Bread, Dairy, Meat, Vegetables" or "Makes more with: Fuel".
- Scrapped: boxes around rows that share a need, and slash and plus marks before the row icons.
