# Town needs: power coverage, reach and the town window's Power row

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Coverage in play (user, 2026-10-29). In the user's 1024 game (Breeway Transport, 2020-05), 112 of 162 towns, 72%
  of all residents, have no power station within 96 tiles. 25 stations stand, 38 towns of 1,000 or more residents are
  out of reach, the biggest 6,742. The town window gave no hint, and a room of 1 to 3 t closed a station's intake after
  one truck. Agreed (user): the power row says why a town gets no power and shows small needs in kilos, and a power
  station's room is at least one truck or wagon load. Open, since needing to fund an industry for a town's power
  reads weird (user): A, every town keeps a power station in reach, placed at map generation and when a town is
  founded without one (49 more stations at a 96-tile reach, 24 at 128, 14 at 160). B, each town draws only from its
  nearest station at any distance (up to 13 towns a station, the farthest 296 tiles). C, a coal yard in each town
  like the stores (user: not a fan). Built (2026-10-29, jgrpp 2a7dfb7): a power station whose towns want any coal has
  room for at least 25 t, and for 8 days of their want when that is more. On the standing save every power station
  opened with a 25 t room, and AI coal lines filled three of them to 25 t in the first month. In a new 512 map game
  (seed 7, 1950, day length 28), a station whose one waiting town wanted 44 kg a day took 25 t of a 30 t feed and none
  of 5 t more, then shut at the next midnight. One fed 10 t stayed open, took 15 t of a 20 t feed the next month and
  shut at 25 t. A station no town asked had no room and refused 25 t twice. The regression run passed, 4 months of sync
  test and 6 of play. The bench took 6.46 s against 3.57 s for stock JGR, with three other builds and another regression
  run on the PC. Known: the 26 t tipper semi leaves 1 t aboard at an empty station, and a station on the 25 t floor
  reopens at 12.5 t, so after its first load it takes half of each load.
  Decided (user, 2026-10-29): A at map generation and B for everything else, with the reach raised from 96 to 128
  tiles. Map generation gives every town with no power station in reach one, placed where it covers the most such
  towns, 24 more on the Breeway map. A town with none in reach draws from the nearest power station at any distance:
  one founded later, a hamlet, one in an old save or one whose station closed. The town window shows which station
  powers the town, so the player knows where to take coal (user). The row (user, 2026-10-29, A over a list in the
  Needs window): under Wishes met, "Power: 33% from Lowmoor Power Station, 41 tiles NE", naming the station that
  feeds the town. A click scrolls there and Ctrl+click opens a viewport, like the grocery rows. While the town is
  short, a line under it gives the coal got of what it needs a day, in kilograms under a tonne. A town waiting at its
  founding size reads "no coal yet at" the station. The floor (user, 2026-10-29): two loads of the 26 t tipper semi,
  52 t, so an intake reopening at half has room for a whole truck. Up to 52 t can then sit behind a closed intake when a
  town's asks move to a nearer station.
  Built (2026-10-29, jgrpp 0599aef): the reach is 128 tiles, a town with none in reach draws from the nearest power
  station at any distance, and a power station's room is at least 52 t. In a new game map generation places a power
  station for the towns with none in reach, each where it covers the most of them, and no town was left out of reach
  on any test map. A 1024 map (seed 7, low town count, normal industries) got 18 for its 67 uncovered towns of 145 in
  9 ms. On a high town count (seed 11) it got 26 for 228 uncovered towns at normal industries, 45 for 588 at minimal
  and 45 for 614 with none, in 27 to 82 ms. A 2048 map with no industries got 175 for 2,539 towns in 363 ms, and a
  2048 map with many seas and lakes 181 for 2,946 in 465 ms. On a copy of the Breeway save every one of the 162 towns
  now has a power station, 84 through the fallback, the farthest 296 tiles away (Livercombe Rivers). On the standing
  save a station on the floor took 52 t of a 60 t feed and none of 5 t more, shut at 48 to 52 t, stayed shut at 27 t,
  reopened at 26 t and then took all of a 26 t feed. The motorway and deep bay scene tests, which make new maps,
  still pass. The regression run passed, 4 months of sync test and 6 of play. The bench took 5.86 s against 3.22 s
  for stock JGR with another session's build on the PC. Its daily power pass took 467 us, against about 220 us on the
  other sessions' builds before, from the wider reach.
  Built (2026-10-29, jgrpp 158060a): the Power row under Wishes met, with the station named by the 8 short compass
  points (N, NE and so on). A town under its founding size reads "none needed yet from" its station, and the growth
  row says only "Waiting for power:" short of coal, no coal yet or no power station on the map. Under imperial units
  the shortfall line stays in tons. On the standing save Wrenington read "Power: 100% from Plardston Power Station, 80
  tiles NW", Pradingtown "0% from Weninghall Power Station, 118 tiles W" over "0 of 948 kg of coal a day", Gredston on
  the fallback "0% from Drudhattan Power Station, 184 tiles SW" with "Waiting for power: short of coal", Ronnington at
  its founding size "no coal yet at Frinningwell Power Station, 27 tiles N", and with all 27 power stations closed a
  town read "no power station on the map". A click scrolled the main view to the station, Ctrl+click opened a viewport
  on it, and the row's tooltip says so.
  Decided (user, 2026-10-29, "name the feeder"): the row first named the station the town asks first, the nearest,
  so it could read 100% beside one with no coal while a farther one fed the town. It names the feeder instead, and
  the share still counts every station the town draws from.
  Built (2026-11-19, jgrpp ba14337597): the row names the station that gave the town the most coal at the last pass,
  the nearer on a tie, and the nearest while none gave any. A click and the tooltip follow it, and each pass redraws
  the open town windows. On the standing save Villagarza draws from two stations, 52 and 64 tiles away. With no coal
  at either the row named the nearer. With coal only at the farther it read "Power: 1% from Central eléctrica de
  Casas del Cangrejo, 64 tiles NE". With coal at both the nearer met the whole need and was named, and with both
  nearly empty, giving 154 and 184 kg, the one giving 184 kg was named. The user approved it from a screenshot
  (2026-11-19), finding the text correct but the town window wordy, to judge again in play.
