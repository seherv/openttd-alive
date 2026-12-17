# Town needs: everyone buys

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

Every resident of a town buys from its stores and burns coal at its power stations, not only the residents past the
founding size (user, 2026-11-17). Freight earned too little: on the standing save only 1,665 of 220,000 residents
needed deliveries, and PeepsAI's freight company earned what one or two of its trucks cost to run
([town-needs-money.md](town-needs-money.md), Freight on call measured). The founding size still keeps a town alive at
its full size with no deliveries, as if supplied from off the map. Passenger pay waits until freight is measured again
on this change (user, 2026-11-17). The user gave the go without further rounds. The rules below are my defaults
inside that pick, and each one the user can change is marked (default).

## Two shares of a town

- The growth share is the residents past the founding size, as today. They keep everything they do today: shopping
  trips, goods and clinic trips, meals out, lunches, and every shortage effect on growth, homes and Needs met.
- The founding share is the rest, up to the founding size. It buys its use from the stores as a daily draw at the
  town's home step, with no trips (default). Trips for every resident would add about 0.6 trips a resident a day,
  for 220,000 residents on the standing save, where freight needs only the cargo.
- The founding share takes what everyone else leaves (default). A draw leaves a store 2 peep days of its shelf's whole
  use, at most half its room, where a full shelf takes deliveries again. That is freight on call's low line, so a draw
  never makes a store low. At a power station it leaves 3 days of the growth burn after the day's growth round. A
  store fed to its room then feeds the founding share all the way down to half, and the other buyers keep 2 days of
  stock between loads, or at a busy store what half its room holds. A draw also takes the oldest stock its shelf
  throws out at the close that follows, even under that line, since no buyer can reach it first.
- When a store or power station runs short, the founding share goes without and nothing else happens (default). A
  town never shrinks below its founding size and never waits for what its founding share lacks.
- Supplying the founding share changes nothing else for the town in this step (default). Needs met, mood and growth
  read the growth share only, as today.

## What each need does

- Groceries: each grocery's use counts every resident who shops there, whichever town they live in, on the grocery
  split as today. The founding share draws its part of each food a day.
- Wares (fuel, clothes, furniture, household goods, medicine): each shelf's use is its even share of the whole
  town's use. Fuel's growth share flows as today, then the founding share draws. The other wares' growth share keeps
  its trips.
- Meals out: each eatery's use counts the whole town's meals as well as the bar meals. The founding share draws its
  evening meals and lunches at its own town's eateries (default, a draw has no work site to eat near). Bar meals
  already count every retiree and stay as they are.
- Building materials follow building sites and stay as they are.
- Power: a town's need is 4 kg of coal a peep day for every resident. Each power station hands out its coal in two
  rounds, nearest town first in each: the growth share first, as today, then the founding share from what is left.
  The powered share that holds growth and empties homes reads the growth share only, as today.
- A town at its founding size no longer asks its power stations for its next house's burn, since its founding share
  burns coal. A shelf nobody uses keeps its next house's room, as today.

## What follows

- The freight planner's want, linked production's need and freight on call's low stock all follow a shelf's use, so
  they now count the whole town: the stores take about 100 times more on the standing save. A shelf's room follows
  its store's size since 2026-11-19 ([town-needs-delivery-room-and-stocks.md](town-needs-delivery-room-and-stocks.md),
  Shelf room by store size).
- What the founding share draws counts as sold, in the industry window and the stats.
- The town window's food, ware and power lines show the whole town's use and what it got (default).
- A town nobody supplies plays exactly as today.

## Checks

- Standing save: a grocery, a ware store, an eatery and a power station each show a room and use for the whole town,
  take deliveries up to it, and sell the founding share's draw. A town fed only for its growth share keeps growing.
- A town at its founding size with every store empty keeps its size and reads as it does today.
- Peep cost and the home step against peeps before the change, sync and reload as the save change needs.
- Freight and passenger income over 12 months with `peeps_money lines`, against the figures in
  [town-needs-money.md](town-needs-money.md), then the passenger pay question goes to the user.

## Built (2026-11-17)

- Built as above with every default, in jgrpp d9cea653a5, with no save change. `TownPower::need` holds the whole
  town's need, and the growth part comes off it by the founding size ([peeps-industry.md](../peeps-industry.md) Power).
- The founding draw leaves a portion and 2 days of the shelf's whole use, at most half its room, so it never greys a
  store or turns a shopper or diner away. Before the room followed the store's size (2026-11-19), it left 2.5 days of
  the shelf's whole use, half a 7-day room less a day.
- The town window's Power row reads 0% rather than no coal yet when the town got nothing, since the station may hold
  coal it keeps for other towns' growth.
- A power station's founding round leaves 3 days of the growth burn there plus a unit of coal. With only a unit, a
  station fed every few days ran the growth share short between deliveries (the growth got 1 t of 34 t on a test
  day). A keep of the room's 8 days blocked the founding round at a full station once a town passed about 8 times
  its founding size.
- The town window shows no food or ware figures, so only its Power row moved to the whole town. The industry window
  shows the whole-town room. Founding draws show in `peeps_info` (founding draws) and the shelves' sales.
- Standing save checks: a fed town of 5,887 sold the draw at its groceries, fuel, clothes, clinic and cafés, and a
  power station gave a town of 6,001 its whole 65 t a day. A town at a 50% founding size fed twice its growth share
  grew 6,466 to 6,791 in 12 peep days (6,713 before the change). A town at its founding size with empty stores held
  5,896 residents and the same row as before.
- Keep checks: a town at a 95% founding size given a bread load of a few days' growth use drew none of it for its
  founding share, and the growth share ate it over the next peep days. A town at a 10% founding size with its groceries, fuel and every
  power station fed to their rooms got its whole 69.5 t of coal a day, and its founding share drew its full food.
- Keep checks with the 3-day size room (2026-11-19, jgrpp dd2bbf2948), on town 15:
  - At a 50% founding size with every grocery but one emptied, that one took 3,736 resident-days of use a day against
    its 4,500 room. Its founding share drew down to half the room, 2,250, and the growth share's trips ate the rest.
    With the old keep the founding share there drew nothing at all.
  - At a 50% founding size with bread every 3 peep days, more than the growth share eats in that time but less than
    everyone's, no bread ran out in 12 months. Vegetables each peep day at about a grocery's use sold at the
    supermarket at 858 resident-days a day against 836 before, so the founding share drew them there too.
  - At a 95% founding size, a bread load of 224 to 281 resident-days a grocery lasted 5 months at the growth share's
    pace, 3 to 41 a day. The founding share, about 900 a day of use, drew none of it.
  - At a 95% founding size, a vegetable load of 117 to 174 resident-days a grocery sold to the growth share for 6
    peep days, and on the 7th, the day it was due to rot, the founding share took what was left. Nothing spoiled
    anywhere on the map in 10 months.
  - At a 10% founding size, fed every peep day, no food ran out, its Shops share held at 96%, and each grocery's sales
    stayed within 5% of the build before.
- Keep checks with the 2-day size room (2026-11-19, jgrpp 8074de6fee), the same tests on town 15:
  - The grocery left alone took 3,736 resident-days of use a day against its 3,000 room. Its founding share drew down to
    half the room, 1,500, and the growth share's trips ate the rest, down to 375 the next peep day.
  - At a 50% founding size with bread every 2 peep days and vegetables each peep day, no food ran out in 12 months, and
    the supermarket sold 850 resident-days of vegetables a day against 858 with the 3-day room. With bread every 3 peep
    days, more than the 2-day room holds, bread ran out in months 3 and 6.
  - At a 95% founding size, the vegetable load sold to the growth share, and the founding share took what was left on
    the day it was due to rot. Nothing spoiled anywhere on the map in 10 months.
- Peep cost on the standing save, unchanged: home step 88 us average against 90 before, power pass 72 us against 66,
  and splitting every town's grocery use 5.4 ms against 5.4 ms.
