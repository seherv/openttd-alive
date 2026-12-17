# Town needs: building materials and power, power pass

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

Which station a town draws from, the reach and the town window's Power row are in
[town-power-coverage.md](town-power-coverage.md).

- Building materials and power (user picked B, 2026-10-09). The heavy chains need a sink past goods. Power is a need
  like food: a town past its founding size burns 4 kg of coal a head a day at a power station that reaches it, an
  unpowered share counts as a slow miss that holds growth and sheds, with a cause line in the town window, and nothing
  changes while nothing is fed, since the founding size is self-sufficient. Every resident burns coal
  [since 2026-11-17](town-needs-everyone-buys.md). Materials set the building pace, never
  stop a town: a town builds slowly on its own, and a home delivered its 1 t of metal, 4 t of wood and 100 kg of glass
  per resident at a builders' yard (a new store kind, town and city look) is finished at once, so a served town grows
  visibly faster. Power to the company's electric trains stays as decided. Reach (user, 2026-10-09): a station ranks
  the towns within 96 tiles by distance, nearest first, and hands out power until the day's coal is spent, so the last
  town gets a share, two stations' reaches add since a town takes from the nearest with coal left, and the flat cap
  keeps placement meaningful where one well fed station would power the map. Coal runs through the stock and intake
  rules, so a full station refuses. The station window lists the towns it powers with each share.
  - Power pass built (2026-10-11, jgrpp 0d33ef8). Once a peep day, at midnight before the crews close their day, each
    town needs 4 kg of coal for each resident past its founding size, and the power stations within 96 tiles hand out
    their coal, the nearest pair of station and town first, until the town has what it needs or the station's coal is
    spent. A station burns what its towns took from its stock, so its Requires line falls with their use, and its intake
    counts the day's burn as the work: it shuts when the next day's deliveries would not fit and opens at half, as a
    factory's does. The crew no longer works a power station's coal off. A closed power station's towns lose its coal
    at once, and the next pass finds them another station in reach. Nothing reads a town's power yet: what an
    unpowered share does, the rating, news, the power station's town list and its room are open in TODO.md. Saved
    (v29).
    - Readings: "the station window" is the power station's industry window, since the station that brings it coal
      belongs to a company and may serve other industries. The crew caps the burn (user, 2026-12-03): a station hands each town at most its
      crew's output share of what the town wants, 25% with nobody at work and all of it with every shift worked, as a
      factory's output follows its crew. Until then power followed coal alone and a power station short of workers
      cost nothing. Reach counts tiles along the axes from the power station's middle tile to the town centre.
      All pairs sort together, so a town takes from its nearest station with coal left, and a station's coal goes to
      its nearest towns first unless a nearer station already powered them. A town burns by the kilogram while the
      stock counts whole tonnes, so a station takes whole tonnes and keeps the rest of the last one for the next day.
      The residents past the founding size are those the stores' ware shelves count.
    - Measured on the standard save, 27 power stations: as saved, 21 towns are past their founding size and need 3 to
      4 t of coal a day, of which 4 power stations give 0.3 t. With founding sizes at 70% of today's residents, 354 or
      355 towns need 250 to 330 t a day as homes empty and fill, and 13 or 14 power stations give them 62 to 67 t from
      their stocks. The pass takes 40 to 100 us, about 60 to 70 us at a midnight of play.
    - Tested with the founding sizes at 70%. Power station 437, with no company station near it and 253 t left from
      earlier, powered Plardston at 33 tiles, Wrenningwell at 56 and Wrenington at 80, 10.5 t a day. With its stock
      cut to 4 t, Plardston kept all it needed, Wrenningwell got 38% of its need there and the rest from
      Granway-on-sea Power Station at 61 tiles, and Wrenington, with no other station in reach, got none. A town at
      its founding size needs none. Pradingtown, with no power station in reach, fed food for 5 months, grew 114
      residents past its founding size and needed 0.46 t a day with none got. Closing Granway-on-sea Power Station
      took Granway-on-sea's and Wrenningwell's coal at once, and the next pass powered Wrenningwell from a station 75
      tiles off, while Granway-on-sea, with none other in reach, stayed at none. A closed intake refused coal fed to it. A
      sync test fed every power station, ran passes, emptied station 437 and closed Granway-on-sea Power Station on
      both sides with no desync, and the standing regression run passed, 12 months of sync test and 6 of play.
    - Known: a power station's room is 8 days of its deliveries, which a coal line makes far larger than its towns
      burn. Granway-on-sea Power Station, fed by ChooChoo, holds 1,961 of 3,152 t and refuses coal while its three
      towns burn 4.2 t a day, so it reopens at half after about 90 peep days, two years at day length 28. A power
      station with no town past its founding size in reach burns nothing, so it fills and refuses coal until one grows
      past it. As saved, few towns are past their founding size, so most AI coal lines meet a full power station
      within a month, and an unload order keeps the coal aboard while the intake stays closed. Coal no longer vanishes at
      a crew's pace, so the map's coal, 10 times the use in the demand model, waits on power and building to spend it.
    - Decided (user, 2026-10-12 and 10-15), the five open points of the power pass:
      1. An unpowered share is a check of its own, like the food wait, apart from Needs met. Past its founding size a
         town grows only while 75% or more powered, and under 50% powered one home goes grey every 4 peep days. The
         growth cause row reads "Waiting for power: 0 of 3.8 t of coal a day" (Wrenington, its station out of coal),
         and Needs met stays what its rides and shops make it.
      2. A power station's room is 8 days of what its towns burn, so it takes about what they use and the plan sends the rest of a coal line's load to another taker. One whose towns need nothing takes no coal.
      3. Power has no effect on company ratings. ChooChoo's coal keeps Granway-on-sea growing and earns its freight, nothing more.
      4. News only once homes start going: a People item when a town falls under 50% powered, such as "Wrenington is
         losing homes, no power station in reach has coal", and one when it is back over 50%, "Wrenington has power
         again", with the Shops items' limits (companies the town rates, one item per town and kind every 30 peep
         days). The growth stop under 75% sends none, since a town that grows until its coal runs short sits there
         often.
      5. The power station's industry window lists its towns under Requires, one row each, at most 3, as in "Wrenningwell: 1.3 t a day, 38% of its need", then "and 3 other towns".
  - Power need built (2026-10-15, jgrpp e14639b). Past its founding size a town grows, and refills its empty homes,
    only while 75% or more powered. Under 50% powered it empties one home every 4 peep days through the empty home
    path, and its grey homes come down after 4 days, as Needs met's do, once the house set's minimum life passed. The
    growth cause row reads "Waiting for power: 2.0 of 5.6 t of coal a day", and the same test holds growth, refills
    and an empty home's land info, which says first why the home went grey: "Emptied while power in Pradingtown was
    under 50%". A power station's room is 8 days of what its towns wanted of it at the last pass. A People item tells
    when a town starts losing homes for power, naming why, and another when it has power again. The power station's
    industry window lists its towns under Requires, "Wrenningwell: 3.3 t a day, 100% of its need". Saved (v30): why
    each empty home went grey, what each town wanted of each station, and each town's coal from stations closed since
    the pass.
    - Readings:
      - "What its towns burn" reads as what they wanted of the station at the last pass: the need the nearer stations
        left, whether it had the coal or not. A station out of coal burns nothing, so a room by burn never lets coal
        in. A station whose towns nearer stations already power has no room and refuses coal, as one whose towns need
        nothing does.
      - A town at its founding size needs no coal, but it grows past that size only while a power station in reach
        holds coal, as the food wait holds a town at its founding size. Otherwise it builds a house past the size,
        loses it for want of power and builds it again. Its row reads "Waiting for power: no coal in reach". Only a
        share a pass measured past the founding size empties homes, so such a town keeps its grey homes. Under its
        founding size power sets nothing.
      - "One home grey every 4 peep days" reads as one home when none of the town's empty homes went grey in the last 4 days, counted from the saved days, so a town already shedding for Needs met loses no extra home. Grey homes come down while power or Needs met is under 50%.
      - The growth row names Needs met first, then food, then power. The power row leaves out the empty home count, which the map shows grey, so the row stays one line.
      - The row rounds the coal got down and the need up, to a tenth, so a short town never reads two equal figures, and none got reads "0". The window rows round to the nearest tenth and the share down.
      - The loss item names one of three reasons: "Pradingtown is losing homes, no power station is in reach",
        "Pruninghall is losing homes, no power station in reach has coal" and "Wrenington is losing homes, power
        stations in reach have too little coal". The back item keeps the decided "Wrenington has power again". The
        loss item goes out at the home step that empties a home for power, which is when homes start going, and the
        back item at the first home step after it that reads 50% or more. At a load, a join or a change of company, a
        town already losing homes for power counts as told, so its back item can come with no loss item before it, as
        the Shops items do.
      - The window lists every town that wanted the station's coal at the last pass, so a station out of coal lists its towns at "0 t a day, 0%", and with none it reads "Powers: no town". A power station never fed reads "no deliveries yet, not accepting" while its intake is closed.
      - A closed power station's towns keep the coal it burned for them at the pass until the next one, since that coal powered the day, so a town another station in reach powers loses no home to the closure. This replaces the coal pass's reading that they lose it at once.
      - An intake never closes at a stock it reopens at, half its room. A power station's room follows its towns, not its deliveries, so an old delivery pace past half the room closed an empty station's intake every other day.
        Every other industry's room is 8 days of its pace, so the rule changes nothing there.
    - Measured on the standard save with founding sizes at 70%: 339 to 355 towns past their founding size, 261 to 278
      of them waiting for power, the pass at 63 to 84 us and the peep tick at 20 to 25 us on average. As saved, the
      pass takes 33 to 40 us and the 6-month play test averages 21.6 to 22.6 us a tick. Once a run, one town's home
      step took 6 to 7 ms, all of it in the old needs shedding, not the power checks.
    - Tested on the standard save at day length 4, the founding sizes at today's residents except Wrenington at 50%
      and Pradingtown and Wrenfingborough at 85%, with Wrenington's only power station, 437, stocked 20, 4, 2, 4 and
      20 t month by month. Wrenington grew at 77% and 75% powered. At 36% it waited ("Waiting for power: 2.0 of 5.6 t
      of coal a day") and lost a home with "Wrenington is losing homes, power stations in reach have too little coal".
      4 peep days later that home came down and a second went grey. At 59% the second stayed grey and "Wrenington has
      power again" went out, and at 100% it refilled and the town grew. Pradingtown, fed with no power station in
      reach, lost a home each 4 peep days with "no power station is in reach". Wrenfingborough, powered and unfed,
      waited for food. Granway-on-sea, at its founding size, grew past it on 52's coal, and Honningstone, at its
      founding size with no coal in reach, read "Waiting for power: no coal in reach". At day length 28, Wrenningwell
      took its power from Granway-on-sea Power Station while the nearer 437 held none. It kept that day's coal when
      the station closed, lost it at the next pass, then a home with "no power station in reach has coal", and got
      power and the back item when 437 was stocked. With every town at its founding size, Granway-on-sea Power Station
      had no room and its intake stayed closed, and ChooChoo's coal stayed aboard. Saves taken after a power home emptied
      and after a closure loaded alike. A sync test at day length 1, its client in a company every town rated, opened
      and closed 437's intake, emptied Wrenningwell's and Pradingtown's homes for power and sent the client their loss
      items, with no desync over 18 months. The standing regression run passed, 16 months of sync test and 6 of play,
      and the bench took 3.82 s against 3.42 s for stock JGR.
    - Known: in a new game every power station now opens for the towns waiting at their founding size, built below.
      Granway-on-sea Power Station still holds about 1,960 t from before the room rule, which its towns burn over
      years, so it refuses coal until then. A coal line that brings far more than the towns burn fills its station a
      day's deliveries at a time and leaves the intake closed for days between.
    - Decided (user, 2026-10-15), power at the founding size: a town waiting at its founding size asks the power
      stations in reach, nearest first up to the first holding coal, for 8 days of what its next house will burn, as
      groceries take food for a town at its founding size. A new coal line then unloads about a tonne there, the town
      sees coal and grows, and from then on the station's room follows what its towns burn. The station's window lists
      such a town as waiting to grow. A town with no coal in reach stays at its founding size with "Waiting for power:
      no coal in reach", sends no news and keeps its homes.
  - Power at the founding size built (2026-10-15, jgrpp 869cf3b). At each daily pass a town at its founding size asks
    the power stations in reach, nearest first up to and including the first whose stock held coal, for its next
    house's coal, the town's mean residents a house at 4 kg each a day. A station's room is 8 days of what its towns
    wanted and its waiting towns asked, so an empty station opens with a room of a tonne or two, and the town grows
    once one in reach holds coal. The power station's window lists such a town among its powered towns, nearest first,
    as "Lonham: waiting to grow". An ask is saved as an entry that burned nothing in the record of what each town
    wanted of each station, so the save version stays.
    - Readings:
      - "Up to the first holding coal" includes that station, so it keeps a small room while the town waits, and the town asks nothing past it. A station holds coal when its stock held a tonne before the pass burned any, the test the growth wait makes all day.
      - "What its next house will burn" is the town's mean residents a house, workplaces included, rounded up and at
        least one, since growth draws the house only when it builds and builds workplaces too. On the standard save
        that is 9 to 17 residents, 36 to 68 kg a day, so a station one town asks has a 1 t room.
      - Every town at its founding size asks, whatever else holds it, so a coal line built before the food line finds its station taking coal.
      - A station whose towns are all under their founding size, or whose waiting towns all reach a nearer station holding coal, has no room and refuses coal, as decided for one whose towns need nothing.
    - Measured on the standard save with every power station emptied and every town at its founding size: 150 towns asked 178 times, and the 27 power stations opened with rooms of 1 to 5 t. The pass took 59 to 75 us, against 33 to 40 us as saved before asks, and 12 to 16 us on a new 512 map.
    - Tested on the standard save at day length 28, every power station emptied and the founding sizes at today's
      residents, as in a new game. Plardston Power Station opened with 3 t for 6 waiting towns. Little Gruningwell
      Ridge Power Station, whose two towns were set under their founding sizes, had no room and refused 5 t. Plardston
      Power Station took 2 t fed to it and shut at the next midnight, and Wrenningwell then asked it alone, not the
      two farther stations. Wrenington and Plardston, fed and both waiting on it, first fell 7% and 5% under their
      founding sizes while renewal rebuilt houses, then grew past them in month 8, each burning 84 kg a day there, and
      the station's room grew from 2 to 4 t. Closing Granway-on-sea Power Station while Granway-on-sea waited on it
      dropped its ask, and with no other station in reach the town kept its homes and sent no news. Honningstone, fed,
      with no power station in reach, read "Waiting for power: no coal in reach" for 8 months and emptied no home. A
      two-plane coal line unloaded 59 t into Lennpool Power Station's 2 t room. In a new 512 map game (seed 7, 28
      towns, 8 power stations, 1950, day length 28) every power station opened with a 1 or 2 t room for 1 to 3 towns.
      1 t fed to one made Grenfingbridge ask it alone, a station whose towns it answered or that were under their
      founding sizes refused 5 t, and closing the station Prunston waited on moved its ask to the next one at the next
      pass. Grenfingbridge, under its founding size once a test airport took down houses, grew past it on that tonne,
      burned 184 kg a day against a 4 t room, and when the tonne was gone read "Waiting for power: 0 of 0.2 t of coal
      a day" and lost a home. Saves holding asks loaded alike. A sync test at day length 4 fed, asked and closed alike
      on both sides, with Plardston past its founding size in month 7, and no desync over 7 months. The standing
      regression run passed, 16 months of sync test and 6 of play, and the bench took 3.73 s against 3.14 s for stock
      JGR.
    - Known: a station only one waiting town asks opens the day the nearer station runs out and shuts the day it holds
      a tonne again, with an acceptance item to its company each time, as one powering towns past their founding size
      does. A town no station serves grows about one month in 12, as in the base game, so in the new game no town grew
      on coal alone. Under its founding size a town grows with no check for power, so one that renewal or demolition
      took under it grows past it on whatever coal is there.
