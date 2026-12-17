# Needs loop: grocery stock, shopping trips and the second grocery

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Built 2026-10-08, slice 2 (commits 37f00f6 and 1f4d750): grocery stock, shopping trips and growth past the founding size only with food.
  - Groceries, the village shop among them, keep four shelves: bread (`BRED`), milk (`DAIR`), protein (`MEAT`, `EGGS`,
    `BUGS` or `FISH`) and vegetables (`VEG_`). A shelf counts resident-days, so food from different cargos adds up.
    Cafés and restaurants take no food (Town needs), so a station refuses a food a grocery's closed intake refuses unless
    something else in its catchment takes it.
  - Food a station delivers, after its industries take theirs, goes to the nearest grocery in its catchment that takes
    it, and counts as delivered to the town. Each shelf has a factory's warehouse and intake: 8 peep days of its recent
    deliveries or sales, whichever is more, closed when tomorrow's deliveries would not fit after the day's sales, open
    again at half. Opening or closing an intake updates the stations near at once. Refrigerated food, all but bread in our set, spoils
    after 3 peep days, so its intake never closes and a surplus spoils. Under cargodist a station asks for food by how full
    the grocery's shelf is.
  - Food scale: a unit of each cargo feeds the share of 5,000 residents that an average producer's peep day of it feeds.
    Measured per producer on the standard save at day length 28 with cargo scaled by day length, a peep day makes 163
    grain (for bread and bugs), 236 milk, 191 livestock (for meat), 168 eggs, 105 fish and 390 vegetables. So a unit
    feeds 31 resident-days of bread or bugs, 21 of milk, 26 of meat, 30 of eggs, 48 of fish and 13 of vegetables.
    Producers there run at 30 to 40% of their rate for want of workers, greenhouses by towns at 80%, so a fully staffed
    producer feeds up to about three times as many. The scale works from production runs before cargo scaling, so it
    holds at any day length and cargo scale.
  - Shopping: residents of a town above its founding size shop on the peep days where their index plus the day is a
    multiple of 3, with the chance that a resident is one of those above the founding size, so nothing is saved per
    peep. A peep without a job shops between 8:00 and 19:00 instead of its day's plans, a worker in its evening window
    (a night worker in the afternoon) instead of an evening out. It goes to the nearest grocery with food within 32
    tiles, on foot within 16 tiles, twice the walk to work, else by a planned ride there and back from the 4 nearest,
    and takes home 3 days of each food. Each shopping trip whose nearest grocery with food lies beyond that walk adds to
    a shop demand between the stations it would ride between, which halves about every 2 peep days and which the plan
    reads as commutes, so it routes the rides shoppers take.
  - Shopping is a need beside work rides, in the Needs met share and the Needs window's Shops row. Each trip counts
    once, walked or ridden, a quarter for each food found. A trip that falls through on the way there found nothing, and
    the way home is not counted. Cause rows: "142 shoppers found no milk in Ashby", "shoppers found no food", or the
    skipped ride. The Needs met share sets the rating target, so unfed residents lower it.
  - Growth and refills past the founding size wait for food in the town's groceries. The growth cause row reads "Waits
    for food in its shops" or "3 empty homes, waits for food in its shops", and in a town with no grocery "Waits for a
    food shop to open" (REDESIGN.md Why a building is grey). A town under its founding size grows back without food. A
    map without food stops its towns at their founding sizes, with no special rule (user, 2026-10-08). The founding size
    counts the residents of houses still under construction, since world generation and founding leave about 1 house in
    7 unfinished, and those residents would otherwise start above it and unfed.
  - Each town's groceries close their day at its home step, and the stock of the step's groceries goes into the tick checksum. Saved in `XSLFI_PEEPS` v20. A save from before it loads with empty groceries.
  - Measured on the standard save at day length 28 over 6 months, nothing fed: its towns held 200k residents above their
    founding sizes, grown over 20 years. All 454 such towns were held from growing every month, against 3 to 8 with the
    build before. About 1,500 homes emptied in the first month and 600 to 860 came down each month after, and residents
    above the founding sizes fell to 106k. About 200k shopping trips a month found no food in reach. Peep cost averaged
    75.7 us a tick against 76.9 for the build before, run side by side on a busy machine, with peaks up to 8.8 ms on the
    steps where a month's grey homes come down, against 1.5 ms.
  - Fed through `peeps_feed` each month, at day length 14, so that a month of 2 peep days is shorter than the shelf
    life, with cargo scaled by day length, over 8 months: 3 cities, 3 towns of 2,600 to 2,900 with one grocery, and 3
    villages of about 400. A fourth city got its eggs by 4 planes to an airport by one grocery, delivered through the
    station, and the other foods by `peeps_feed`. Villages read 78 to 98% needs met and grew, one from 33 houses and 427
    residents to 36 houses and 645. The one-grocery towns read 26 to 41% for shopping and the cities 59 to 64%, since
    many of their shoppers live beyond walking range of a grocery with no planned ride. Each month 11k to 12k shopping
    trips walked, 0.5k to 0.9k rode, and 10k to 11k found neither. Bread piled up until up to 33 intakes closed, and the
    perishable surplus spoiled, about 300k resident-days a month against 135k to 147k sold. A save from this run reloads
    with its stock and shop demand.
  - A new 512 map started 5,034 residents above its founding sizes before they counted unfinished houses, and none after.
  - A dedicated server and a client that joined it stayed identical through 16 months on the standard save at day length
    1, and through 5 months at day length 4 with groceries the server stocked before the join and both sides fed each
    month. The bench on a new map took 3.50 s against 3.18 s for stock JGR, as before.
  - Shopping walk (user, 2026-10-08), built 2026-10-08 (commit 9832280): shoppers walk to a grocery up to 16 tiles away,
    twice the walk to work, since people get their shopping home on their own means far more than they commute on them.
    Past 16 tiles they ride as before. Every leg of a shopping trip walks on that range: out, home, and on from a stop
    short of either end. Other trips keep 8 tiles. With the 8-tile walk a fed town of 2,700 with its one grocery read
    about 30% for shopping and a fed city about 60%, since residents of towns past 1,000 live a mean 9.8 tiles from a
    grocery, so a town never grew on food alone.
    - The saved shop demand keeps its meaning, shopping trips a day that need a ride, now only those past 16 tiles. A save from slice 2 loads with demand for trips of 9 to 16 tiles that now walk, which fades in a few peep days.
    - Measured with the fed test above, side by side with the build before, 8 months at day length 14. Each month 15.5k
      to 20.3k shopping trips walked against 9.1k to 12.1k, 0.2k to 0.3k rode against 0.5k to 0.9k, and 3.1k to 3.7k
      found no ride against 9.4k to 11.6k. Trips that found every food rose from 8k to 10k a month to 13k to 17k. In
      month 4, 213k resident-days of food sold against 133k, and 251k spoiled against 305k. Shop demand fell from about
      180 rides a day over 8 station pairs to about 80 over 4.
    - The three fed cities read 91 to 97% for shopping and 93 to 97% needs met, against 52 to 65%, and grew every month
      (houses 697 to 708, 605 to 644), where before all three were held back all 8 months. The city fed eggs by plane
      read 76%, since its other groceries had no protein, and grew. Two of the one-grocery towns read 90 to 94% for
      shopping, against 38 to 46%, and grew every month, from 2,595 to 2,977 residents and from 2,591 to 3,020. Villages
      read 100%.
    - The third one-grocery town, 2,900 residents, read 62 to 65% for shopping, against 25 to 30%, and 68 to 74% needs
      met, just under the growth line, and was held back every month. 30% of its residents, 879, live 17 to 28 tiles
      from its grocery, with no station near: the grocery stands 10 tiles west of the centre, and the town spread east
      to a satellite 22 tiles from it. The other two towns have 8% of their residents past 16 tiles. A passenger line
      between those homes and the grocery is what the rule asks for there. Open for the user: whether a spread town
      should also get a second grocery, or its grocery stand nearer the middle of its homes.
    - Peep cost on two side-by-side pairs, on a busy machine: 75.6 and 74.9 us a tick against 67.4 and 77.0 for the
      build before, within the noise between runs. The bench on a new map took 4.05 s against 3.20 s for stock JGR, and
      the build before 3.90 s against 3.11 s on the same machine. A dedicated server and a client that joined it stayed
      identical through 16 months on the standard save at day length 1, and through 5 months at day length 4 with
      groceries stocked before the join and both sides fed each month.
    - Second grocery for spread towns (user, 2026-10-09, built 2026-10-09, jgrpp 08e5daa): a town builds another grocery
      once about 500 of its residents live past the 16-tile walk from every grocery, whatever the count table says. Fed
      one-grocery towns of 2,600 to 3,000 grew on food alone, but one with 30% of its residents 17 to 28 tiles from its
      grocery read 68 to 74% needs met and stayed held back below the 3,000 that brings its second grocery, so food
      alone never freed it. A ride to the grocery still counts as before.
      - Built: each town's daily home step counts its residents past the walk from every grocery, any town's, and saves
        the count. Where it reached 500, the monthly store step counts again and founds a grocery, a village shop under
        1,000 residents, at the far home whose walk reaches the most of them, by the due store's placement rules over
        the far homes that reach at least half as many, on a site that brings at least one of them within the walk. It
        shares the one store a month with due stores, and the two go first in turn by month, so neither waits more than
        a month. The new grocery counts toward the town's groceries, so the count table's next one comes when the town
        outgrows both. The count takes every resident, so a town at its founding size, whose residents do not shop yet,
        builds one too. The user kept it (2026-10-09): the town needs food to grow past its founding size, and the
        grocery then already stands where those homes are.
      - Measured on the standard save at day length 28: at load 10 one-grocery towns of 1,606 to 2,728 residents had 508
        to 1,019 past the walk. Each built a grocery in the first month, which left 30 to 367, and none needed a second.
        Towns just under, 464 to 487 (one with a satellite 22 tiles out), built none in 6 months, and one that grew past
        500 built one. A town that lost its only grocery, 2,563 past the walk, built one where the walk reached most,
        leaving 720, then a second the next month, leaving 123. A player's grocery among a town's far homes, founded
        after the count, took it from 554 to 39, and the town built none. With every clear tile within 40 of a town's
        far homes bought, its grocery took the one site left that reached them, a dead-end road its builder may clear,
        and brought 315 of 682 within the walk, so the town stopped at 367. Fed every month, a spread town's Shops share
        rose from 30% to 92% in three months, until it outgrew the fixed feed and ran out of milk, and a satellite
        town's from 50% to 98% in four, partly the fading of the unfed months before. The count takes 0.7 ms a peep day
        for the 113 towns past 500 residents, at most 17 us in one town's step. A dedicated server and a client that
        joined it stayed identical through 16 months at day length 1 while towns built 12 such groceries.
  - Food sets the food half of each company's rating target (Company ratings below, built 2026-10-09).
  - Known: a town that grows back past its founding size by part of a home it cannot shed keeps a few residents above
    it, who shop and miss without food. A night worker's afternoon shopping ride is not checked against its shift.
    Shoppers get off only at stations covering a grocery's north tile, as commuters do at workplaces.
