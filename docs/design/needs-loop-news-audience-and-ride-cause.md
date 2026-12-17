# Needs loop: who hears town news and ride versus food causes

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Built 2026-10-08 (commit 345b4ab), decided after slice 3 (user, 2026-10-08): who hears town news, shortage items only after food, and the shoppers item.
  - Town news goes only to a company the town has a relationship with: one with a rating there, listed in the town
    window (vanilla `have_ratings`, set the first time anything the company does moves its rating in that town). In the
    user's words, "only send news for towns we've actually had relationships with". It covers the shortage, back and
    shoppers items, and the hamlet item by the parent town's rating. The stranding item keeps its own rule, sent only to
    the company that carried the stranded peeps, which ties it to them already. The place it names, a depot on open
    land, a crash site or another company's station, can lie in a town that company never had a rating with, and the
    item would be lost there.
  - A company that gains a rating mid-shortage hears of it then: a town counts as told only once an item reached the
    local company, so the item goes out at the town's next home step after the rating appears. A change of local company
    rereads every town for the new company, taking its shortages under way as told, so switching companies announces
    none.
  - A shortage item goes out only for a town whose groceries have held food before, so the item reports a loss. Each
    shelf keeps whether a delivery ever left a shopper's portion on it (saved, `XSLFI_PEEPS` v21). An item naming a food
    needs a grocery of the town the cause names to have held that food and now lack a portion of it, and one saying the
    shoppers found no food needs a grocery that held some food and now holds none. So a town fed three foods is never
    told it is short of the fourth, and a town whose second grocery never got milk sends nothing while the first keeps
    it. An unfed town shows its state through grey groceries and its growth line. A save from before v21 holds no such
    shelf, so its towns send no food item until fed.
  - When a ride is the biggest Shops cause, "Ashby's shoppers can't reach its shops" goes out below 75%, and "Ashby's
    shoppers reach its shops again" past 85%. The user wants explicit warnings like this one. The item needs groceries
    of the town that have held food, so a town never fed sends none. That food may since have run out, and its shoppers
    then pass the empty groceries for a fed one 17 to 32 tiles off and miss the ride there, which is what the cause row
    shows. A ride tops the row only when it outweighs all food misses together, below.
    - Built 2026-10-08 (jgrpp 316509e), decided by the user the same day: every cause row and the shortage item count
      all food misses as one cause, weighed by their sum and named by the biggest food, against each ride reason (and
      town, until ride reasons summed over towns on 2026-10-09, Town mood), so a food outage reads as one in both. A
      shopper short of one food misses a quarter of a trip, so before, two or three foods out lost the row to a spread
      town's standing ride misses, while the item waited for more trips missed for food than for rides, and no item went
      out. The town window's Needs met row follows the same rule, still summing work and shopping misses of one reason
      and town, so it names a food only when the Shops row does. A row for a single cause reads as before. Rows and
      items are display and local news: the build before and this one, played side by side for 14 and 20 months, kept
      identical game state, their logs differing only in cause rows.
    - Measured on the standard save at day length 14 with cargo scaled by day length, fed through peeps_feed. Nudworth,
      2,900 residents with one grocery, 736 of them past the shopping walk and a quarter of its shoppers missing a ride,
      lost milk, protein and vegetables in month 7 and gained a rating with the local company in month 10. The build
      before kept the row on "216 rides skipped, no station near Nudworth" and sent nothing for 3 months, then
      "Nudworth's shoppers can't reach its shops" once food came back in month 12. This build's town window and People
      window named milk from month 9, "547 shoppers found no milk in Nudworth" in month 11, "Nudworth is short of milk"
      went out the month the rating came, and "Nudworth has milk again" in month 19, once a plane line from month 12
      carried its far residents to the grocery and the share passed 85%. Plonnton, out of milk and vegetables, sent
      "short of milk" where the build before sent nothing.
    - Towns where a twentieth to a seventh of the shoppers miss a ride (Tintbridge, Hufield, Trutburg, Gintown, Panford)
      sent their food item as the share first fell below 75%, one or two months earlier than the build before, which
      waited for one food to top the ride misses. Towns out of milk alone with hardly any ride misses (Mufingbridge,
      Hendingbury) read 82 to 94% and sent nothing, as before. Where the food misses sat at the ride misses
      (Sonningstone-on-sea, Mufingbridge with its neighbours unfed), the row moved between the ride and milk from month
      to month, with one item.
    - Known: a town where a sixth to a fifth of the shoppers miss a ride (Prinnley, Heningway, Wrudington) still sends
      "can't reach its shops" when its food runs out, since the share falls below 75% within a peep day while the food
      misses are still building up, and the row moves to the food within the month. The back line at 85% is out of reach
      while a sixth of a town's shoppers miss a ride, so such a town never hears its shortage is over. A food the town
      never held, as vegetables in Dretston and Slindington, stays the biggest food and blocks the item when milk runs
      out there, which took Dretston to 49%. The Needs window's Shops row is blank while Needs met reads 95% or more,
      when the item can still go out. Decided (user, 2026-10-09), all four, built below: the item is decided a peep day
      after the share crosses 75%, once the food misses have built up; the back item goes out once the share is past 75%
      and the cause the item named no longer tops the row; the item names the biggest food the town ran out of while the
      row names the biggest food, so a food the town never held no longer blocks it; and the Shops row shows whenever
      the Shops share is below 85%, whatever Needs met reads.
    - Built 2026-10-09 (jgrpp 1966b98). The first home step that finds the Shops share below 75% only notes the town,
      and the next, a peep day later, decides the item if the share is still below. The back item goes out once the
      share is past 75% while the town still shops and the cause the item named no longer tops the Shops row, which
      names no cause from 85%. A food item's cause is its food, so the row moving to another food ends it, and a ride
      item's cause is any ride, since the item names none. The item names the biggest food that a grocery of the town
      those misses name ran out of, while food still weighs against each ride reason by the sum of all food misses. The
      Needs window's Shops row follows the Shops share alone, naming its cause below 85% and blank from 85%. News reads
      state only: the build before and this one played the same steps to identical game state.
      - Measured on the standard save at day length 2, a month about 0.28 peep days, with a new local company rated in
        the test towns, fed through `peeps_feed`, against the build before on the same steps. Sarhill, fed all four
        foods, lost milk and protein and sent "short of milk" a peep day after the build before did. With milk back and
        vegetables cut, its row moved from milk to protein while the share stayed near 55%, and nothing went out. Fed
        again, it sent "has milk again" as the share passed 76% with protein topping the row, 7 months before the build
        before did at 85%. Prinnley, where a sixth of the shoppers miss a ride, lost milk, protein and vegetables, sent
        "short of milk", and sent "has milk again" at 81% once rides topped its row, where the build before, reading 84%
        at most, never did. Nonston, never fed vegetables, lost milk and protein and sent "short of milk", which the
        row's vegetables blocked before.
      - Heningway, its Shops share pinned by `peeps_needs <town> <permille> shops`: 70% for 0.85 peep days with one home
        step inside sent nothing, and 70% held sent "can't reach its shops" at the second home step below. Milk and
        protein then ran out with the share still at 70%, and the row moved from rides to milk with nothing sent. At 80%
        "reach its shops again" went out, since no ride topped the row. Losing milk alone, unpinned, Heningway sent
        "short of milk" where the build before sent the ride item.
      - The Needs window: Nonston at 98% Needs met and 67% Shops names "393 shoppers found no vegetables in Nonston",
        blank in the build before. Sarhill at 90% Shops and 91% Needs met has no Shops cause, where the build before
        named its ride misses. The standing sync test (16 months) and play test passed, and the bench took 4.62 s
        against 3.51 s for stock JGR, with other tests running beside it.
      - Known, from review and the runs: Prinnley losing milk alone still sent "can't reach its shops", since its milk
        misses topped the rides only half a peep day after the item was decided. A food the town never held holds the
        share at 75% at best, so Nonston never gets its back item, stays told, and its next outage sends nothing. The
        back test reads the row's biggest food while the item names the biggest food the town ran out of, so a town with
        several groceries where a food it never held tops the row can hear "has milk again" while a grocery is still out
        of milk. One shelf dropping under a portion names the item with a quarter trip of misses.
      - Decided (user, 2026-10-09, to build): the item is decided two peep days after the share falls below 75%, since a
        food's misses take about a day and a half to build up. It names every cause that has cost at least one shopper's
        trip, the bigger first, still one item per shortage, so a spread town that runs out of milk hears "Prinnley is
        short of milk, and some shoppers can't reach its shops". The milk chain is the slow fix and a stop by the
        grocery the quick one, and naming only the bigger hid one of them (user). A food cause clears once every grocery
        that ran out of that food holds a shopper's portion again, whatever the share, so a food the town never held
        never holds back the back item. The back item goes out once every named food has cleared and either no ride was
        named, the ride misses fell under one shopper's worth, or the share is back past 75%. It names the foods back,
        and adds "and its shoppers reach its shops" only when the ride misses fell under one shopper's worth, so a
        spread town whose standing ride gap was there before the shortage hears only "Prinnley has milk again". A
        ride-only item clears as built, past 75% once rides leave the row. The town window's cause row still names the
        biggest cause alone, so the item can say more than the row but never something else.
