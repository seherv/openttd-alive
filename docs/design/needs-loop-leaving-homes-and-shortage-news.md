# Needs loop: leaving homes, grey groceries and the shortage item

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

Closes the decided rule that unmet needs make peeps leave or stop moving in. Until now nothing read happiness, so service never changed town size. The user picked houses that come down, the needs share as the pace and the food scale. The rest are defaults unless the user objects.
- Changes show on the map first (user, 2026-10-07). Windows get at most a short line or a cause row, never a wall of text.
- A town remembers its founding size: its residents when peeps first move in, or when it is founded mid-game (saved). Leaving never takes it below that.
- The Needs met share (work rides, and food once stores keep stock) sets the pace, once a peep day:
  - Under 50%, the town empties homes holding up to 5% of its residents above the founding size a day at a 0% share, scaling to none at 50%, so an unfed town loses its growth over a few peep weeks.
  - From 50% to 75% it holds steady.
  - From 75%, grey homes refill first, then the town grows at its usual rate.
- People leave a whole home at a time, the home whose residents are least happy on average. Its peeps leave the map, and population counts the residents living in the town.
- An empty home is drawn grey, with the recolour crashed vehicles use, which works for every house set without new art.
  If the town still needs to shed people after 4 peep days, about a game month at day length 28, the house comes down
  and leaves its plot empty. A grey home that refills gets its colours back.
- A town grows past its founding size only while its groceries hold food. Without that check an unfed town would grow, starve, grey and demolish over and over.
- Residents up to the founding size eat from local gardens, so only those above it use store stock.
- Food scale (user): one average producer, through its factory, feeds about 5,000 residents' worth of its food. A town needs all four foods (bread, milk, protein, vegetables), and a store short on one counts a quarter of a miss.
- Shopping: each resident above the founding size shops about every 3 peep days at the nearest grocery with stock within
  32 tiles, walked or ridden like any trip. Food delivered to a station goes to the nearest store in its catchment that
  takes it, kept per store with a warehouse and an intake like a factory's, and refrigerated food spoils after 3 peep days
  as it does there.
- A grocery with every shelf empty is drawn grey too. Shortage news (REDESIGN.md News) carries a view of the town.
- Slices: the founding size, leaving and the grey look with the needs share as it is (work rides), then grocery stock, shopping trips and the growth check, then grey stores and shortage news. General stores, hospitals, schools and restaurants follow on the same rules.
- Slice 3 defaults (2026-10-08, unless the user objects): a town's shortage item goes out when its Shops share falls
  below 75%, where growth stops, so it warns before homes empty under 50%, and names the food from the town window's
  cause row. The item saying the food is back goes out when the share climbs past 85%. Both follow REDESIGN.md News: one
  item per town and kind every 30 peep days and a view of the town. Who gets them was decided after slice 3, below.
- Built 2026-10-08, slice 1 (commit 31ac96a): the founding size, homes that empty, grey and come down, refills, and
  growth held back by the needs share, with work rides as the only need so far. Each town takes its home step at its own
  time of day, so a map where every town sheds spreads the work over the day. A save from before it takes each town's
  residents as its founding size, so no town sheds until it grows past what it had. The town window's growth line says
  "Town is not growing" over one cause row, "9 empty homes, needs met under 50%", "3 empty homes, waits for needs met to
  reach 75%", "3 empty homes to fill first" or "Waits for needs met to reach 75%", and none while the game itself keeps
  the town from growing. A grey home posts no mail, stores are placed by the homes people live in, and a house a set
  gives a minimum lifetime stays grey until it has stood that long.
  - Measured on the 4-AI save at day length 28 with every town's founding size set to half its residents and needs held
    at 20%: 947 homes emptied in 531 towns in the first month, the first ones came down after 4 peep days, 1,696 had
    come down by month 3, and residents above the founding sizes fell from 156k to 119k. Held at 60%, nothing changed.
    At 90%, all 949 empty homes refilled within the month. peeps_check and the game's cache check stayed clean every
    month, two runs matched exactly, and a save with empty homes reloads with them grey. A dedicated server and a client
    that joined it stayed identical through 22 months at day length 1, from 923 grey homes through demolition and
    refilling.
  - With nothing forced, over 6 months: 17 to 33 of 686 towns were held from growing at a time, 20 homes emptied and 16
    came down, all in towns whose needs fell under 50%. Peep cost stayed at 29 to 32 us a tick. Shedding in every town
    at once cost 38 ms on one tick before each town got its own step, mostly unlinking leavers from crowded wheel slots.
    After, the peak is 1.6 ms while homes empty and 8 ms on the step where a month's grey homes come down together.

- Built 2026-10-08, slice 3 (commit 7d1f1ef): grey groceries and shortage news.
  - A grocery, the village shop among them, whose shelves hold no shopper's portion of any food is drawn grey on every
    tile, with the recolour empty homes use. It reads the saved shelves only, so a joining client draws the same, and a
    delivery gives it its colours back at once. On a new map and on the standard save every grocery starts grey until
    food comes, towns at their founding size included, since such a town cannot grow without food either.
  - The shortage item goes out at a town's home step once its Shops share, the Needs window's Shops row, falls below
    75%, and names the food of that row's cause: bread, milk, protein, vegetables, or food when the shoppers found none.
    When that cause is a ride, which names no food, the shoppers item below goes out instead. The item saying the food
    is back goes out past 85% and names the food the shortage item named, though the cause may have moved to another
    food meanwhile, so it answers the item the player read. It also needs the town to still count a shopping trip: a
    town whose shoppers are gone, as when it sheds back to its founding size, reads full as their trips fade, with no
    food found.
  - Shortage items and back items each have their own 30 peep day gap, and a town counts as told only once an item goes out, so its items always alternate, short then back. A share that crosses back inside the gap waits for it, and the item goes out then only if the share still lies past the line.
  - What a client told is not saved. On the first tick after a load, a join or a change of local company, every shortage under way counts as told, so a load announces none, and a client that joins mid-shortage skips its shortage item and may still send the back item.
  - A town short of one food and nothing else reads just above 75%, since each trip finds three of four foods, so a town otherwise served in full sends no item. A real town has a few other misses: the city below read 69% without milk and sent it.
  - Measured on the standard save at day length 14 with cargo scaled by day length, fed through peeps_feed each month
    for 32 months. Tredingham, a city of 11,600 with 8 groceries, read 92% for shopping when fed. With milk stopped from
    June 1972 it fell to 75% by 1 August, when "Tredingham is short of milk" went out, then held at 69% with needs met
    at 72%, so it stopped growing and emptied no home. Milk came back in December, the share passed 85% in 6 weeks and
    "Tredingham has milk again" went out on 16 January 1973.
    - Sarhill, 3,850 residents with 2 groceries, got no food from June 1972. Milk, protein and vegetables ran out within
      a peep day, shopping fell from 90% to 57%, and "Sarhill is short of milk" went out on 1 July, milk being first of
      the three equal causes. Bread lasted 2 more months, and the groceries kept their colours until it ran out, grey
      from 1 September. Needs met fell to 41% then, and homes emptied from September, 17 by January. Food came back on 1
      December, the groceries got their colours back at the first delivery, the empty homes refilled by March, and
      "Sarhill has milk again" went out on 2 April 1973 as the share passed 85%.
    - Two towns that were not fed sent "has food again" after the resumption. The fed groceries held the only food on the map, so their shoppers found it there.
    - Without the still-shopping condition, 135 towns sent "has food again" on the same run after their shoppers had faded out.
  - A new 1024 map with ITL and both sets, nobody served, 12 months at day length 28: 27 shortage items, 24 of them in months 4 and 5 and then 1 or 2 a month, from unfed towns that regrew past their founding size and shed homes, and no back item. Each town tells once until it is fed.
  - A dedicated server and a client that joined it stayed identical through 7 months at day length 4, with groceries the
    server stocked before the join, both sides feeding a city and a town in months 1, 2, 6 and 7 and nothing between, so
    7 of the city's 8 groceries went grey and some got their colours back. The standing sync test (16 months at day
    length 1) and play test passed, peep cost read 55 to 62 us a tick, and the bench took 4.22 s against 3.45 s for
    stock JGR.

- One shortage gets one item. The town remembers the cause the item named, and the back item answers it, "has milk
  again" or "reach its shops again", though the cause may have moved meanwhile, between foods or between a food and a
  ride. Shortage items and back items each keep one 30 peep day gap, shared by food and ride items, so a town's cause
  moving never doubles its news.
- The shortage line stays at 75%, so a town missing one food and nothing else sends no item. The user wants such details kept somewhere for the towns a player follows, easy to ignore otherwise (open in TODO.md, with how much news a player gets before ignoring it).
- Measured on the standard save at day length 14 with cargo scaled by day length, fed through peeps_feed, over 12
  months, with a new company that has built nothing (`peeps_newcompany`) as the local company. With a rating in every
  town it got 8 items. Plonnton, 2,900 residents with one grocery at about 70% for shopping, its far residents missing
  rides, sent "can't reach its shops" on 11 January 1971. Flutown sent the same on 19 January, and "reach its shops
  again" on 21 July after a plane line from May carried its far residents to the grocery, its Shops share going from
  69% to 82% by July and 90% by January. Nonston and Sarhill, fed until April, cut off for 3 months and then fed
  again, sent "short of milk" on 22 May and 15 June and "has milk again" on 6 and 15 November, and Nonston its hamlet
  item on 17 December. About 420 towns never fed sat under 75% all year and sent nothing, where slice 3 told every
  company about each.
  - The same run with no ratings heard nothing until `peeps_rating` gave it one with Nonston on 1 July, mid-shortage. "Nonston is short of milk" went out on 7 July, the back item on 6 November and the hamlet item on 17 December, and nothing about the other towns.
  - Every town fed once at the start, the same five each month, all rated, 3 months: 423 items: 362 "short of food"
    from towns whose groceries ran out with no food in reach, 15 short of vegetables, 2 short of milk, and 44 "can't
    reach its shops", most from towns whose own groceries ran out with a fed grocery 17 to 32 tiles off. Those towns
    sent nothing while the item needed food in the town's groceries.
  - A new 1024 map with nobody serving, 12 months at day length 28, with a company every town rates: no item, against 27 in slice 3. 7 to 12 towns sat under 75% from month 4 on.
  - A dedicated server and a client that joined company 5 stayed identical through 8 months at day length 4 from the
    rated run's end save, with three towns fed each month and Nonston and Sarhill not. The client sent "Nonston is
    short of milk" when the milk the save's shelves had held ran out, so the held shelves load and travel in the join.
    The standing sync test (16 months at day length 1) and play test passed, peep cost read 59.6 us a tick, and the
    bench took 5.12 s against 3.61 s for stock JGR on a machine busy with other runs.
