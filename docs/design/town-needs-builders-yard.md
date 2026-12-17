# Town needs: building materials and power, builders' yard and growth row

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Builders' yard, scoped (2026-10-16). Art cut (commit fb08ad7): the sheets in art/store_builders_town (2x1) and art/store_builders_city (2x2), cut against the mockups Gemini saw, with the school's climbing frame taken off the town yard's back tile.
  - Measured on the standard save at day length 4, the founding sizes at 70% and every town fed and powered each
    month: Plardston (2,546 residents, 204 houses) started 25 homes over 7 game months, about 11 residents each.
    Town growth and building run on the game calendar, so a game month's pace is the same at any day length. A home
    stands as a building site for 24 tile loops, about 83 game days (11 peep days at day length 28), so about 10
    stood at a time. At that pace its homes take 156 t of wood, 39 t of metal and 4 t of glass a game month.
  - Decided (user, 2026-10-16). Past its founding size a town keeps at most one building site plus one per 100
    houses, each building as long as today, and starts no home while it has that many. So an unserved Plardston (204
    houses) keeps 3 sites and finishes about 1 home a month, a third of today, and a site whose materials its town's
    yards hold finishes at once, so a served town starts homes at today's pace and shows few sites. Only homes a
    town starts at or past its founding size wait, as with food and power: renewal and regrowth up to the founding
    size build as today and take no site place, and at the founding size a yard holds the next home's materials. A
    site finishes only once its town's yards hold all three materials for it, so wood alone waits in the yard, which
    shuts at its room, and the yard's window says the homes wait for metal and glass.
  - Defaults for the build, unless the user objects:
    - Counts follow the store table: the town look, Builders' Yard, from 1,000 residents, one per 3,000, as petrol
      stations and general stores, and the city look, Builders' Merchant, from 5,000, then one per 10,000, as
      service stations. A village gets none, and a player can found one there. The standard save's 110 towns past
      1,000 would hold one each, and none is past 5,000.
    - Each yard keeps a shelf each of wood, metal and glass under the stock and intake rules, and its room follows the
      shelf room rule (Shelf room and full stocks built, above). With the pick there, it is 7 days of what the homes
      its town starts at its growth pace take, its share among the town's yards, and at the founding size the next
      home's materials.
    - A town's yards count together, and its oldest site takes materials first. Materials no site needs wait in the yard, and the next home finishes the moment it starts.
    - A home takes materials for each person it holds, residents, jobs and beds alike, so a workplace builds as a home of its size does.
    - Materials leave company ratings alone, as power does, and send no news, since they never stop a town.
    - The yard's window shows its shelves in the stock lines, "Wood: 120 of 300 tonnes in stock", "Metal: no
      deliveries yet, homes wait for it". The growth cause row reads "Building 3 homes slowly, no metal or glass",
      or "no builders' yard" in a town without one, after the needs, food and power rows.
- Builders' yard built (2026-10-16, jgrpp 71170f5). The store set has a Builders' Yard (town look, 2x1, 6 jobs) and
  a Builders' Merchant (city look, 2x2, 25 jobs), counted as the store table says, each with a shelf of wood, steel
  and glass under the shelf rules. Past its founding size a home a town starts stands as a building site, and the
  town starts none while it keeps one site plus one per 100 houses. A site finishes at once when its town's yards
  together hold 4 t of wood, 1 t of steel and 100 kg of glass for each person it will hold, oldest site first, else
  it builds at the old pace. The town window's growth row and the yard's stock lines say what the homes wait for
  (REDESIGN.md Town window, Industry window).
  - Readings, unless the user objects:
    - "Metal" is the Steel cargo, so the yard's window and the growth row say steel. Kept (user, 2026-10-16).
    - The growth pace a yard's room follows is the pace its town started sites lately, in people a peep day, each
      home step moving it a quarter of the way to that day's starts, as a shelf's sales pace moves. The town's
      growth rate overstated it about fivefold: it would give Pradingtown room for 78 people a day.
    - Each yard has room for at least the oldest site's materials and its town's mean home, whatever its share, so one yard alone can finish either, at the founding size too. A yard no site has started for yet opens with that room.
    - A yard's intake also opens before half full while the oldest site lacks that material, since an intake closed past
      half its room would refuse what the site waits for until the site finished at the old pace. A payment opens it
      at once, and its station learns of it at its next acceptance update, since a payment can come inside
      unloading.
    - A house that holds nobody, such as a park, is no site, nor are renewal, world generation, a new hamlet's
      houses and houses a player places. The cap holds every house a town starts, a second house a growth step adds
      beside a new road and Expand town included, and holds the whole growth step, roads, suburbs and hamlets too,
      as the food and power waits do.
    - A yard that closes takes its materials with it, as any store's stock goes, and its town's sites keep waiting.
  - Tested on the standard save at day length 28, the founding sizes at 70% and every town fed and powered each month:
    - Unserved, Dreningworth (3,183 residents, 201 houses) kept its 3 sites with "Building 3 homes slowly, no wood, steel or glass" and grew 7 houses in 6 game months, about one a month, as the decision expects. Wrenington (3,080 residents, 246 houses) kept 3 too.
    - Served, Plardston (2,574 residents, 204 houses), its yard filled to its room each month, grew 22 houses in 6 game months to 2,975 residents, the pace it had before the build (25 homes in 7 months). Ganingwell Ridge, served the same way, grew 11.
    - With 2 planes flying wood into Plardston's yard and its steel and glass fed, 13 sites finished at once over 6 months. Wood was the limiting material, so most payments came as a plane's wood unloaded.
    - Ganingwell Ridge's yard, fed wood alone, held 121 t, its intake closed at its room, and its window read "Wood: 121
      of 144 tonnes in stock, not accepting" and "Steel: no deliveries yet, homes wait for it", the town row
      "Building 3 homes slowly, no steel or glass". Cleared while its 3 sites waited, the row read "no builders'
      yard", the wood went with it, and the town founded a new yard within the month.
    - Sonburg, its founding size raised to its residents, held its next home's 21 people's materials, 84 t of wood, 21 t of steel and 2.4 t of glass, closed all three intakes and started no site.
    - A player's yard founded in Cheningway, a village of 207 residents, for £23,437, and fed. Expanding the village
      finished one home at once and left the next waiting at the old pace, "Building 1 home slowly, no wood, steel
      or glass", with 1 person's wood left. Villages without a yard read "Building 1 home slowly, no builders' yard"
      (Sontfield, 259 residents).
    - Cheningway's wood, set to 10 people's share, past half its room of 19 and under its site's 13, with every intake then closed, reopened at the next home step.
    - Clearing a waiting site freed its place.
    - The store set test founded 3 yards and 3 merchants as a player and saw both whole, and every check passed, the Department Store's too this time.
    - A sync test at day length 4 from the phase saves fed Ganingwell Ridge's steel and glass and Dreningworth's
      three materials in month 1 and every yard all three in month 2, and closed every intake in month 4, with no desync
      over 6 months, while 66 sites finished at once, 40 of them in the month after every yard was fed. The standing
      regression run passed on the final build, 16 months of sync test and 6 of play, and the bench took 4.62 s
      against 3.93 s for stock JGR on a shared machine.
  - Known:
    - The oldest site goes first, so a big workplace holds every home behind it until the yards hold its share.
      Plardston's 110-person site needed 440 t of wood, and while its yard held 223 t the row read "no wood, steel
      or glass". The row now says "short of wood, no steel or glass" there (Row wording built, below).
    - A yard's room follows the sites its town starts, which the cap holds back, so an unserved town's yard keeps about one home's room, and a company starting deliveries sees the room grow over a few peep days as sites start and finish.
    - At day length 1 a home step comes every 7 game months, so the room's pace barely moves and the room stays near one home's.
    - A payment that leaves a yard short opens its intake at once, but a yard short with its intake closed for another reason, after a NewGRF reload, waits for the town's home step, up to a peep day.
- Row wording built (2026-10-18, jgrpp f07afa2, user 2026-10-16). The growth row says "no" for a material the town's
  builders' yards hold none of and "short of" for one they hold some of but too little for the oldest site, the ones
  held some of first: "Building 3 homes slowly, short of wood, no steel or glass". Steel stays the material's name.
  - Readings, unless the user objects:
    - With every missing material short the row lists them with "and", "short of wood and steel" or "short of wood, steel and glass", since the town lacks each of them, while the "no" list keeps "or". A mix reads "short of wood and steel, no glass".
    - A yard holds some of a material when its window shows at least 1 t of it. The window rounds its stock to the
      nearest tonne, so that is 0.5 t. A person's share would contradict the window both ways: 3 t of wood, shown as
      3 t, is under one person's 4 t, and one person's 100 kg of glass shows as 0 t.
    - The yard's stock lines keep "homes wait for it", which holds for a short material and a missing one alike.
  - Tested on the standard save at day length 28, with the founding sizes at 70% and every town fed and powered for 3 months, then the yards fed by `peeps_feed`. Each town's oldest site held 13 people, so it needed 52 t of wood, 13 t of steel and 1.3 t of glass:
    - Dreningworth, nothing delivered: "Building 3 homes slowly, no wood, steel or glass". Plardston, 25 t of wood:
      "Building 3 homes slowly, short of wood, no steel or glass". Wrenington, 60 t of wood and 5 t of steel:
      "Building 3 homes slowly, short of steel, no glass". Sonburg, 20 t of wood, 5 t of steel and 1 t of glass:
      "Building 2 homes slowly, short of wood, steel and glass".
    - Little Gruningwell Ridge, the map's longest name, given a plane line so the game lets it grow, then 20 t of wood and 5 t of steel: "Building 2 homes slowly, short of wood and steel, no glass", the longest form. The window widened to fit it, about 490 px.
    - After its sites were paid, Sonburg's yard kept 0.1 t of glass, shown as "Glass: 0 of 6 tonnes", and its next 2 sites read "no wood, steel or glass". Wunley's kept 0.7 t, shown as "Glass: 1 of 2 tonnes", and its next site read "short of glass, no wood or steel".
    - A town the game itself keeps from growing, one with no served station, shows no cause row, as before, so Little Gruningwell Ridge without its plane line read only "Town is not growing".
    - The standing regression run passed on the final build, 16 months of sync test with no desync and 6 of play, and the bench took 4.04 s against 3.13 s for stock JGR on a shared machine.
