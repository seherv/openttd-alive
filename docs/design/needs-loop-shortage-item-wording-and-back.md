# Needs loop: shortage item wording, food-back test and back items

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Built 2026-10-09 (jgrpp 0c1a12e). The second home step after the one that first finds the Shops share below 75%
  decides the item. It names each food whose misses reach one shopper's trip and that a grocery of the town those
  misses name ran out of, biggest first, or "food" alone once shoppers found no food at all, since that word takes
  in the others. The ride part follows when a ride reason reaches one trip, "some" while the biggest ride reason
  is under all food misses together and "even more of its" past them, so "even more" goes out exactly when the
  Shops row names a ride. With no food to name, a ride that tops the row sends the ride item as before. The town
  keeps each food with the town it was named for, and the back item tests those groceries, needing one of them to
  hold the food, since a grocery cleared meanwhile has no shelf left to run out.
  - Measured on the standard save at day length 4, a month about 0.56 peep days, every town fed all four foods
    each month through `peeps_feed`, the test towns' stock thrown out right after by `peeps_spoil`, and a new
    local company rated in them. Plardston lost milk, protein and vegetables at both groceries from month 3, fell
    to 68% in month 4, and sent "Plardston is short of milk, protein and vegetables, and some shoppers can't reach
    its shops" in month 8, its standing 50 trips of ride misses against 220 for the foods. Fed again from month
    13, it sent "Plardston has milk, protein and vegetables again" in month 20 as the share passed 75%, with no
    ride part, since 60 trips of ride misses stayed. Keningwell, out of milk at both groceries and then at one
    alone, read 75% to 83% with nothing sent while the one stayed out, and sent "has milk again" the month after
    it refilled. Two towns that lost three foods for 1.1 and 1.7 peep days fell to 55% and 45% and sent nothing.
    Druningbury, out of bread, read "even more of its shoppers" while its ride misses led and sent "some shoppers"
    once the bread misses overtook them.
  - Cheningway, a village out of all food, sent "Cheningway is short of food, and some shoppers can't reach its
    shops". Fed again with its share held at 70% by `peeps_needs`, it sent "Cheningway has food again, and its
    shoppers reach its shops" 4.5 peep days later, once its 4 trips of ride misses faded under one. Three villages
    with no ride misses sent "short of food, residents are starting to notice" and, fed again, "has food again" at
    the next home step with the share still held at 70%. Nunworth, its shoppers riding to a neighbour's grocery,
    missed 65 rides against under one trip of food and sent "Nunworth's shoppers can't reach its shops".
  - Grinfingburg, a village whose only shop was cleared mid-shortage, heard "has food again" a month later, once the shop the town built in its place was fed. Without the hold test it would have gone out with the new shop empty.
  - Loading the month 9 save mid-shortage repeated no item, and the back items came in the same months as in the
    run that kept going. A dedicated server and a client in the rated company played that save 48 months at day
    length 1 with identical state, their logs differing only where `peeps_store` says whether the town rates the
    local company, which the server has none of. Only the client sent news: "Wrunningpool is short of milk,
    protein and vegetables, and some shoppers can't reach its shops" 3 peep days into its cut. The standing sync
    test and play test passed, peep cost read 33 to 34 us a tick, and the bench took 3.72 s against 3.0 to 3.1 s
    for stock JGR.
  - Known: the back item's ride part needs every ride reason under one trip, and misses halve every 2 peep days,
    so 4 trips take about 4 peep days to fade and 50 take 11, while the share passes 75% within a few peep days of
    the groceries refilling. So the ride part shows only where the share stays under 75% while the misses fade,
    and a town whose shortage itself sent shoppers riding further usually hears only "has milk again". A load or a
    join inside the two-day wait takes the shortage as told, so that town never hears its item: Keningwell, whose
    item went out a month after the save in the run that kept going, heard nothing after the load.
  - Known, from review: a food clears on one portion at the home step, so a grocery whose deliveries fall short of
    its sales can read refilled just after one and send "has milk again" while most shoppers still miss milk, and
    the 30 peep day gap then mutes the next shortage item. Waiting for the food's own misses to fall under a trip
    would take about 14 peep days after 150 trips. A ride-only item holds the shortage until the share passes 75%
    with no ride on top, so a food outage after it goes untold, and at the deciding step a ride on top beats food
    misses still under a trip. "Some" and "even more" weigh all food misses, a food never held included, so they
    agree with the row but can read "some" where more shoppers missed a ride than the food named. A load, a join
    or a change of local company reads only towns below 75% with an item due now, so it forgets a told item whose
    foods are back or whose share sits above 75%, and its back item never goes out. In the sync test, Plardston
    and Keningwell, refilled but still below 75%, lost theirs when the client left its company for a month and
    came back.
  - Decided (user, 2026-10-09, to build), for the first two: a food counts as back once every grocery of the town
    that ran out of it holds a shopper's portion at two home steps in a row, as the shortage item waits two peep
    days. A food that runs out while a ride-only item is told gets its own item, "Ashby is short of milk", a new
    cause a delivery can fix.
  - Built 2026-10-09 (jgrpp 6c0ac2e), the first of the two. A food counts as back once every grocery of the town
    that ran out of it holds a shopper's portion at two home steps in a row, a peep day apart, so the back item
    goes out at the second, and a step that finds one still out starts the count again. The second, an item for a
    food that runs out after a rides-only item, is built below.
    - Measured on the standard save at day length 1, a peep day about 7 months, against the build before on the
      same steps: every town fed all four foods each month through `peeps_feed`, a new local company rated in
      every town, and the test towns' Shops share held at 80% by `peeps_needs` once refilled, so only the food
      test held back the back item. Keningwell, told "short of milk and protein, and some shoppers can't reach its
      shops", was refilled for one home step and emptied before the next. The build before sent "Keningwell has
      milk and protein again" at that step. This build sent nothing then, and sent it 21 months later, at the
      second step after a refill that lasted. Plardston got milk back three steps before protein, and neither
      build answered while protein was out. Once protein was back, this build answered a step after the build
      before, and so did Pluwood's "has food again". Every other item was the same, and the game state matched the
      build before line for line over the 80 months.
    - The standing sync test and play test passed, and the bench took 4.44 s against 3.51 s for stock JGR.
    - Known, from review: both steps read the shelves at the same time of the peep day, since a town's home step
      falls on the same tick each day. A grocery restocked just before that time every peep day reads back at both
      while its shoppers miss the food the rest of the day. Counting the food's own misses over the day would
      avoid it. A load, a join or a change of local company still forgets a told item whose foods are back, so its
      back item never goes out, and every food shortage now spends a peep day in that state before its back item.
  - Decided (user, 2026-10-10, to build), the second: the food item that follows a rides-only item gets its own
    answer. "Ashby has milk again" goes out once the milk counts as back at two home steps, whatever the ride
    misses do, and the town is then back on the rides-only item, answered by "reach its shops again" as built. A
    second outage in the same ride shortage sends nothing, so one shortage sends at most four items. The food item
    goes out past the 30 peep day shortage gap and its answer past the back gap, so the ride's answer is not held
    30 peep days.
  - Built 2026-10-10 (jgrpp 06112bd), the second. A town told only that its shoppers can't reach its shops sends
    "Ashby is short of milk, residents are starting to notice" at the first home step that finds a food the
    shortage item would name, one a grocery of the town its misses name held and ran out of, with a shopper's trip
    of misses. "Ashby has milk again" goes out at the second of two home steps in a row that find it back,
    whatever the share and the rides. Both skip the 30 peep day gaps, waiting for neither and starting neither,
    and still need the town to rate the local company. The ride's answer goes out as built, before or after the
    food's, and the shortage ends once both went out, with one item a home step and the food's answer first when
    both are due. A food that runs out after the food item, or while the ride's answer is due, sends nothing in
    that shortage, even while the back gap holds that answer, since the share then says the shortage is over.
    - Measured on the standard save at day length 1, a peep day about 7 months, against the build before on the
      same steps over 80 months: every town fed all four foods each month through `peeps_feed`, a new local
      company rated in every town, the test towns' Shops share held at 70% by `peeps_needs` from month 3, so their
      standing ride misses sent "can't reach its shops" in months 19 to 24, foods thrown out after each feed by
      `peeps_spoil`, then the share held at 90% so the ride's answer came due. Game state matched line for line.
      The build before sent the same ride items and answers and none of the food items.
    - Druningbury, the case the combined form held 14 months, lost milk in month 26 and sent "short of milk" in
      month 31. With milk back from month 40 it sent "has milk again" in month 52, its share still at 70%, and
      "reach its shops again" in month 66, 6 months after the share went to 90%. Wrondhead Cross, out of milk and
      protein together, sent "short of milk and protein" in month 29, "has milk and protein again" in month 50 and
      "reach its shops again" in month 64.
    - Hetbridge sent "short of milk" in month 34 and "has milk again" in month 55. Milk out again from month 56 to
      70 sent nothing, and "reach its shops again" went out in month 76. Grudhall sent "short of milk" in month
      37. Protein ran out in month 40 and sent nothing, "has milk again" went out in month 58 with protein still
      out, and "reach its shops again" in month 72. Fefingbourne sent "short of milk" in month 34. Milk back for
      one home step, months 40 to 43, sent nothing. With milk back for good from month 51, "has milk again" went
      out in month 62 and "reach its shops again" in month 69.
    - Tronworth, its share at 90% from month 40 with milk still out, sent "short of milk" in month 37, "reach its
      shops again" in month 44 as the build before did, and "has milk again" in month 66. Maningstone-on-sea, its
      share at 90% from the month its milk was first thrown out, sent "reach its shops again" in month 36 and no
      milk item, as the build before did.
    - The standing sync test (16 months) and play test passed, and the bench took 3.87 s against 3.55 s for stock JGR.
    - Known: a food item that never gets its answer keeps the town told, as an unanswered food item already does,
      so its later shortages send nothing until a load. It names the town whose grocery ran out, which can be a
      neighbour the shoppers rode to, and if nobody feeds that grocery again the answer never comes. One home step
      that finds a run-out food with a trip of misses sends the item, so a grocery that dips under a portion just
      before the town's home step can send an item and, two steps later, its answer. A load, a join or a change of
      local company reads a shortage with a food item open as one item naming the food and the ride, so its "has
      milk again" waits for the ride or a share past 75%, as the combined form's does. Druningbury, Hetbridge and
      Wrondhead Cross, saved in month 35 and loaded, sent nothing in 25 months with their milk back and their
      share at 70%, where the run that went on answered them in months 50 to 55. A load after the food's answer
      forgets it, so a later outage in that shortage sends another food item.
