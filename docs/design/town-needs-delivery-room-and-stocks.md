# Town needs: building materials and power, deliveries up to the room and shelf stocks

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Decided (user, 2026-10-15), deliveries only up to the room: an open intake takes a delivery only up to its room,
  and the rest stays aboard as at a closed intake, for the plan to route on to another taker or keep aboard. Every
  industry works this way, power stations, groceries, store shelves and factories alike, so the company is paid
  only for what fits and pay follows what is really used. Lonham waiting at its founding size, Plardston Power
  Station holding 2 t of room: MogulAI's trucks arriving with 240 t unload 2 t and keep 238 t aboard, and a steel
  mill with 100 t of room takes 100 t of a 300 t ore train.
- Deliveries only up to the room built (2026-10-16, jgrpp 352e49b). When a vehicle arrives, the station adds up
  its takers' rooms for each cargo aboard, and the vehicle stages for delivery only what fits, front part first. A
  load the room cuts splits, and the part past the room is staged as freight a closed intake refuses: it stays aboard
  on plain and unload orders unless the plan routes it on from there, and a transfer order puts it off. Each taker
  then takes up to its own room, the nearest first, or under balanced delivery an even share up to each room, and
  the company is paid only for what was taken. Freight no taker takes now stays aboard unpaid where the station
  used to throw it away, so a delivery that finds less room than at arrival, as when another vehicle used it,
  keeps the rest aboard. Passengers, mail and cargo houses take work as before, and freight a transfer order puts
  off for another vehicle counts against no room. The `peeps_feed`, `peeps_deliver` and `peeps_power feed` test
  commands stop at the room too, and `peeps_stuck` counts the freight left aboard past a room.
  - Readings:
    - The room is the intake's own measure: a factory's warehouse or a power station's 8-day room less its stock, a
      shelf's 7 days of its delivery or sales pace less its stock. A shelf rounds its last unit of room up, since
      rounding down would leave a shelf with a small pace no room to grow from.
    - A shelf with no delivery or sales pace yet takes whole deliveries until its first day closes and sets one (until the shelf room build below).
    - Freight past the room that was bound for this station loses its destination, as freight a closed intake refuses does, and takes a route on to another taker or waits aboard.
    - The room counts when the vehicle arrives, less what vehicles already unloading there have staged for delivery.
      Freight kept aboard is delivered there when the room opens while the vehicle still stands at the stop (2026-11-17,
      [../lines-on-call.md](../lines-on-call.md) Freight kept aboard), else it is offered again at its next stop, as
      with a closed intake.
  - Tested on the standard save at day length 28, every power station emptied and every town at its founding size,
    so power stations open with rooms of 1 to 5 t. On the build before, three power stations MogulAI serves took
    100, 240 and 240 t into rooms of 4, 3 and 5 t. Now they held 4, 3 and 5 t, a truck arriving with 20 t at the 3
    t room unloaded 3 t for £75 and kept 17 t, and later trucks kept all 20 t. Over 3 months rooms left 2,509 t
    aboard, counted at each call, and none was lost.
    - Plane lines: Trathill Power Station, with a 2 t room, took 15 t on the build before. Now a plane with 15 t
      unloaded 2 t for £28 and kept 13 t, which rode on to the steel mill at the line's next stop. On unload
      orders into a 3 t room the build before put 274 t into the power station. Now it held 3 t and both planes
      flew full with their coal aboard. Ore planes into a steel mill holding 180 of its 200 t unloaded 5, 7, 3 and
      4 t on their calls, paid £420, £480, £252 and £238, and the stock stayed at or under 200 t. On a transfer
      order into a mill near full, a plane with 29 t delivered 23 t for £1,786 and put 6 t off to transfer, and
      over 3 months 2,597 t went off at that station, against 544 t on the build before, where the intake closed
      instead.
    - Two groceries of one town under one airport, half the residents shopping, given 0.4 t and 0.1 t of bread first: a plane with 6.5 t of bread unloaded 0.9 t, 0.5 t into the village shop's room and 0.4 t into the grocery's, and kept 5.6 t. Nearest first and balanced delivery split it alike.
    - A plane waiting for a full load at Trathill's 2 t room unloaded 2 t for £11 and kept 63 t. Its window listed the 63 t aboard, the power station's window 2 of 2 t in stock. The intake closed full, then opened at a peep midnight with the plane still standing there, and the plane kept its 63 t.
    - On a run before the stopgap covered a shelf's whole first day, a shelf's room ran out partway through a load, and a RoadRunner truck on an unload order kept the other 5.5 t of vegetables aboard.
    - A sync test at day length 1, every power station emptied and every town at its founding size before the join and the stations emptied again in month 2, left 285 t aboard past rooms on both sides, with the power stations at exactly their rooms, and no desync over 4 months.
    - The standing regression run passed, 16 months of sync test and 6 of play, and the bench took 4.27 s against
      3.46 s for stock JGR, sharing the machine with timing runs. 6 months of the standard save took 47 to 50 s
      with this build and 46 to 51 s with the build before, in four pairs run side by side, so the room sum at
      each arrival and the room check at each delivered packet do not show.
  - Known:
    - A shelf's room follows its delivery pace, so a line that fills it at every call grows the room about a
      quarter a day. The village shop above, selling about 190 resident-days of bread a day, held 4.8 t, 100 days
      of it, by the third month before its intake closed (until the shelf room build below).
    - A taker whose stock nothing works off, with a delivery pace under a unit a day, sits full with its intake open, so its station still lists the cargo as accepted and vehicles keep their loads aboard (until the full stock rule below).
    - A station that also serves the industry its freight came from counts that industry's room too, so a vehicle
      can stage more than its takers will take. Its delivery stops where the room runs out, and the rest stays
      aboard without a route on until its next stop. No industry of our set takes a cargo it makes.
  - Decided (user, 2026-10-16), shelf room and full stocks. A shelf's room follows its town, not its deliveries (its
    store's size since 2026-11-19, Shelf room by store size below): 7
    days of its share of what the town's shoppers use, and where the town uses none of it yet, such as a ware in a
    town at its founding size, what its next house would use, as the power stations' asks do. It replaces the
    delivery and sales paces in the room and the stopgap for a shelf never stocked, and the builders' yard follows
    the same rule. Fraston's grocery, 800 shoppers eating 200 kg of bread a day, has a 1.4 t room, so MogulAI's 7
    t truck unloads 1.4 t on its first day and about 200 kg each day after, and Lonham's new village shop, 200
    shoppers, takes 0.35 t of RoadRunner's first 7 t. A stock the day's work leaves full closes its intake, as a
    power station with no room does, and opens again at half as now. Trathill Power Station, full at 2 of 2 t with
    its towns at their founding size, drops Coal from its station's Accepts with the usual item, the plan sends
    ChooChoo's coal elsewhere or the train keeps it aboard, and a factory whose other input sits full while it
    waits for its main one gets the news naming what it waits for.
- Shelf room and full stocks built (2026-10-16, jgrpp 5f51e46). Each shelf's room is 7 days of its use, set when
  peeps move in, at each town's home step and when a store opens or closes, so a store founded mid-game takes
  deliveries from its first day. A new store that shrinks the rooms of its town's other shelves below their stock
  closes their intakes at once. A grocery's use is the food eaten by the residents past their town's founding size
  who shop there, whichever town they live in (every resident since 2026-11-17,
  [town-needs-everyone-buys.md](town-needs-everyone-buys.md)). A ware shelf takes an even share of its town's use of
  the ware, as the shelves already sold it. A town with nobody past its founding size gives each of its shelves its next
  house's use, as the power stations' asks do, and a grocery of the town where none of its homes shop gets the
  same, so a delivery there still lets the town grow. A shelf closes its intake once its stock fills the room and
  opens again at half, with no forecast of deliveries. A factory or power station whose day's work leaves its
  stock at its room shuts too, and opens at half. The delivery and sales paces no longer size any room, and the
  stopgap for a shelf never stocked is gone. A save from before the build sizes every shelf as it loads.
  - Defaults, unless the user objects:
    - A home counts at its nearest grocery holding food in the 32-tile shopping range, where its shoppers go, and
      also at its nearest grocery of all while that one holds none, where they go once it is fed. In Pradingtown,
      half its residents past its founding size, the west grocery's 33% of the use matched its share of the town's
      sales, 390 against 774 resident-days a day at the south one, where an even split gives each half. While both
      stood empty their uses were 505 and 1,102 resident-days a day, together the town's 1,607, so fed together
      each filled to its own week. A first cut that counted every home nearer to an empty grocery than to one with
      food gave each empty grocery the whole town, and the west one took 2.5 t of bread and refused bread for 3
      game months.
    - Each town counts its homes at its own home step, and a grocery adds up what every town gave it. Plindbury, a
      hamlet of 25 residents at its founding size, has a village shop where Wenfingford's and Meburg's border
      homes shop. Its use was 170 resident-days a day while every grocery around stood empty, and 1,048 once it
      alone held food, of which Plindbury's own was 13, its next house.
    - Perishable shelves keep their 7 days of shelf life, longer than the days of its own use a delivery fills
      first, so a shelf filled for its shoppers sells out before its oldest food spoils. Bread and the wares keep,
      as before.
    - A room rounds up to a whole unit, in the window as in deliveries.
    - A grocery of a town past its founding size where none of the town's homes shop gets its next house's use.
      The decision gives that room where the town uses none of a cargo, and this reads it per grocery, since
      growth waits for food at the town's own groceries: with no room there, a town whose homes all shop at a
      neighbour's grocery could never grow. Kept (user, 2026-10-16), though bread keeps, so a little of it there
      lets the town grow while its shoppers go hungry elsewhere, as a town with one fed grocery of two does.
    - A food a grocery never sold still reads "no sales yet" (REDESIGN.md Industry window), unless its intake is closed. Then the line shows its stock, its room and "not accepting", so the window never hides a refusal.
    - The builders' yard plugs in by setting its shelves' use from its own rule. The room, the intake and the delivery cap then need nothing more.
  - Tested on the standard save at day length 28:
    - Pradingtown's two groceries, fed for 3 months, then only the west one after the south one's food was thrown
      out. The west one's use rose from 451 to 1,319 resident-days a day as the south one's homes came to it, its
      bread room from 0.8 to 2.3 t, and its sales from 390 to 605 a day by month 6. Its window read "Bread: 2.3 of
      2.3 tonnes in stock". The south one stayed grey at "Bread: 0.0 of 1.6 tonnes in stock", keeping room for the
      homes nearest it. Fed again from month 7 in place of the west one, it took those homes back, the west one's
      bread room fell to 0.8 t, and the west one, still holding 1.4 t of bread, refused bread for 3 game months
      while it sold it off.
    - Founded mid-game by a new company, a grocery in Pradingtown had its room at once, 427 resident-days a day of
      each food, took the homes nearest it from the south one, whose use fell from 1,114 to 653, and took 0.8 t of
      bread the same day. One in Honningstone took 0.1 t. A second petrol station in Pradingtown halved the first
      one's fuel use, from 1,665 to 796 L a day, and each then took 5,600 L.
    - Founded instead after Pradingtown's shelves were fed, with 1.0 t of bread at the west grocery, 2.0 t at the
      south one and 11,700 L of fuel at the petrol station, the new grocery and petrol station closed all three
      intakes on the spot. The petrol station's room fell from 11,655 to 5,572 L, the west grocery's bread room to
      0.9 t and the south one's to 1.9 t, since its fed shelves still serve the homes nearest the new empty one.
      The new stores stayed open.
    - In a new game, the store set test's 9 groceries all had a use in the first month, before most towns' first
      home step. Loading the standard save, from before the build, gave all 380 groceries a use at once. The store
      set test's acceptance checks passed. It fails only because no Department Store is seen whole in its
      screenshot, as it does at jgrpp 352e49b.
    - A plane on a full load order at Trathill Power Station's 2 t room unloaded 2 t and stood with 63 of 65 t
      aboard. At the next peep midnight the intake closed full, "Trathill Power Station no longer accepts: Coal".
      Emptied in month 3, it reopened with "now accepts: Coal", the standing plane kept its 63 t, and the other
      plane, arriving later, unloaded 2 t, and the intake closed again.
    - Trafingley Steel Mill, its iron ore taken out and its coal set to 200 of 200 t with no delivery, closed its
      coal intake with "Trafingley Airport no longer accepts: Coal (the Steel Mill waits for Iron Ore)". Once ore
      came again, the mill worked the coal down and reopened at 80 t, under half its room.
    - With the founding sizes at 70%, splitting the food use took 3.6 ms a peep day over 355 towns and at most 53 us for one town, each at its own home step. All 380 groceries had a use, and 59 took part of it from another town's homes.
    - A sync test at day length 4, every town's founding size at 80% and Pradingtown's at 50%, fed every shelf,
      every power station and the steel mill's coal in month 2, emptied Pradingtown's groceries and every power
      station in month 4, closed every intake in month 7 and fed every shelf again in month 8. 944 shelf intakes closed
      full by month 3 and 534 more by month 4, and there was no desync over 10 months.
    - The standing regression run passed, 16 months of sync test and 6 of play, and the bench took 3.99 s against 3.12 s for stock JGR, sharing the machine with the sync test above.
  - Known:
    - A grocery's parts from other towns follow those towns' home steps, so they lag by up to a peep day.
- Shelf room by store size, decided (user, 2026-10-29: "supermarkets/hospitals should have max stocks proportional to
  their sizes ... right now all of them take 100 kg of vegatables regardless of size"). Fixed at the size (user,
  2026-11-19: "shop size 3 days is the closest to reality"), after a grocery in a small Spanish town showed 11 t of
  vegetables. Cut to 2 peep days the same day so a store gets a lorry a day, as the user's Mercadona does (user: "go
  with 2 peep days"). Each shelf holds 2 peep days of what the residents its store's look is built for use, from the
  store count table: a village shop 500 residents, a grocery 1,500, a supermarket 10,000, a café or a restaurant 750,
  a clinic 5,000, a hospital 10,000, a petrol station 3,000, a service station 10,000, a general store 3,000 and
  a department store 20,000. The room does not grow with its shoppers' use. A store swamped by the shoppers of empty
  stores near it runs short, and its town needs its other stores fed. The builders' yard keeps its own rule, 7 days of
  its town's building materials, since its room follows the building sites.
  - Restaurants cut (user, 2026-11-19: "the restaurants have EXCESSIVE amounts of food ... as much food as a
    supermarket even. cut down on it by a lot"). A restaurant had room for 5,000 residents, the town size between two
    restaurants, though a town's meals split evenly over its cafés and restaurants. It now has a café's 750. Its
    kitchen, the 4 foods off its menu, holds a week of what tasting meals take, at least 2 portions, which a single
    100 kg unit fills, so most of each unit spoils.
  - A peep day carries a real day's use ([longer-peep-day.md](longer-peep-day.md)), so a resident eats 400 g of
    vegetables a peep day. A village shop has room for 0.4 t of vegetables, a grocery for 1.2 t and a supermarket for
    8 t, a clinic for 0.05 t of medicine and a hospital for 0.1 t, a petrol station for 6,000 L of fuel and a service
    station for 20,000 L.
  - A store at its size takes about half a lorry a day since 2026-12-08, when a peep day's use fell to the real day's.
    A grocery's 1,500 residents eat 1.7 t of the four foods a peep day, 0.6 loads of the light grocery truck, and a
    supermarket's 10,000 eat 11.5 t, half a load of the multi-temperature semi
    ([vehicle-set-figures-and-money.md](vehicle-set-figures-and-money.md)). The room holds the day a lorry brings and a
    day in the back, so freight on call sends a lorry when the store drops under a day, half its room, and one missed
    lorry leaves its shelves stocked.
  - Cost accepted: a 5 t van of one food will not always drop its whole load at a grocery. At a store its town
    barely buys from, milk, meat and vegetables still rot past their 7 days.
  - Busy stores first (user, 2026-10-29, after the review found a big empty store near a station would take all its
    perishables and starve a busy grocery beside it). Each delivery first fills every store up to 2 peep days of its
    own shoppers' use, at most its room, in either station delivery mode, and only what is left tops bigger stores up
    to their size room. A station asks the freight planner as its stores still short of their own days do, the way it
    asks past a closed intake.
- Shelf room by store size built (2026-10-29, jgrpp a8e7307e1b), fixed at 3 peep days of the size in jgrpp dd2bbf2948
  and cut to 2 in jgrpp 8074de6fee.
  `PeepStoreServes` gives each store type its residents from the store count table. Each delivery runs twice, first up
  to every store's own days, then up to its size room, in nearest first and balanced mode alike. The station's ask
  skips a store past its own days while another is short of them. A café's or a restaurant's shelves hold its menu's
  foods, so their room is evening meals and bar meals for 750 residents, and a village shop's food adds bar
  meals for its 500. Freight on call counts a store low only under half its room too, since a busy store's whole room
  can hold under 2 days of its use. A shelf whose day's use is half its room or more never closes its intake, since a
  day's sales take it under half before the next peep midnight can reopen it. Each delivery still stops at the room.
  - Stock about to spoil does not count (2026-11-19, jgrpp 5b3f9c8915). A kitchen's 100 kg unit is 30 to 60 times its room, so its
    intake stayed shut until the whole unit spoiled, and the restaurant went without that food until the next lorry
    and stopped drawing visitors. A shelf's intake, room, want and low line now count only what it holds once its next
    2 spoiling closes throw out their stock. A shelf that sells far less than a delivery reopens and calls freight
    2 peep days before its last delivery spoils. A medicine shelf's spoiling closes come every 9 days, so it counts its
    last 18 days of medicine as gone.
  - Tested at day length 19, where a month is about a peep day, with town 0 fed every food each month and a restaurant
    founded there. Its kitchen held one 100 kg unit, reopened 2 days before it spoiled, took the next and never ran
    empty in 12 peep days. It drew visitors throughout, where before the fix it went without vegetables and a protein.
  - Tested at 3 peep days on the standing save, town 15 at a 50% founding size with every store fed past its room:
    a grocery took 4,500 resident-days of each food, the supermarket 30,000, a petrol station 9,000, a clinic 15,000.
    With every grocery but one emptied, that one's use rose to 3,736 resident-days a day against its 4,500 room. The
    founding draw there and the swamped keep are in [town-needs-everyone-buys.md](town-needs-everyone-buys.md).
  - Tested at 2 peep days the same way: a grocery took 3,000 resident-days of each food, the supermarket 20,000, a
    petrol station 6,000 (16,400 L) and a clinic 10,000 (0.14 t). The grocery left alone with 3,736 resident-days a day
    of use against its 3,000 room never closed its intake. The standing regression run passed, 4 months of sync test and 6
    of play. The bench took 22.5 s, the same as the 3-day room build run in turn with it, on a machine busy enough that
    stock JGR took 14.3 s.
  - Tested with the 7-day rooms of 2026-10-29 on the standard save at day length 28, with infinite money to found
    city stores in 3 big towns:
    - Rooms in resident-days: a village shop 3,500, a grocery 10,500, a petrol station and a general store 21,000, a
      clinic 35,000, a supermarket, service station and hospital 70,000, a department store 140,000. Fed through
      each, a supermarket filled to 69,910 of 70,000, a village shop to 3,500 and shut, a hospital took 0.4 t of
      medicine and a clinic 0.2 t.
    - Ganingwell Ridge's supermarket and a grocery 3 tiles away share one rail station. A supermarket and a grocery
      founded a month earlier use a week of 0.1 t of vegetables each, against rooms of 28 t and 4.2 t. With 0.2 t on
      the supermarket and the grocery empty, 1 t delivered nearest first gave the grocery 0.1 t and the supermarket
      0.9 t, where the nearer store took all of it before. The station asked 32, the grocery's want, not 2.
    - Balanced, 1 t of bread with the supermarket past its week gave each store 0.5 t, the grocery's week first. 1 t
      of vegetables to both empty gave 0.5 t each, and 40 t filled them to 28 t and 4.2 t, leaving 8.8 t aboard.
    - Cafés and restaurants founded in the same towns, on top of evening meals and lunch: each café meal shelf has room
      for 229 resident-days, about 57 kg of bread, and each restaurant's for 1,531.
    - The standing regression run passed on top of lunch, 4 months of sync test and 6 of play. The bench took 5.39 s
      against 3.34 s for stock JGR, sharing the machine with other sessions' runs. The run before the rebase took 6.16
      s against 3.65 s, while other sessions' runs without this change took 6.46 s and 5.30 s.
  - Known:
    - The café and restaurant figures above count evening meals only. Lunch joins the eatery floor in jgrpp 62f3bb8,
      measured in town-needs-meals-out.md (Eatery room counts lunch).
    - In nearest first mode the station asks as the nearest store short of its own week does, so a store a sliver
      short asks the minimum while farther ones are empty, as before this change.
