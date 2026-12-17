# Company jobs: depot mechanics, station staff and HQ offices

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Raised (user, 2026-11-14): "we still don't have people working at depots". Decided early October (decided.md
  Staffing): jobs come from depots, vehicles, stations, airports, docks and the company HQ.
- Agreed (user, 2026-11-14): depots first, then stations, airports, docks and the HQ in one step, all at once.
- Raised (user, 2026-11-14, after the first depot build): a depot fills only from homes within a 10-tile walk or a
  station covering it, so remote yards stay empty ("the logic is kinda circular"). Real operators solve it with staff
  cars, relief points (most driver shifts start on the line, reached on the network) and company vans.
- Agreed (user, 2026-11-14): no drivers anywhere. At the line's end stops they fill themselves ("you don't really have
  to do much to get that number up, unlike factories"), and at the depot they bring back the reach problem. No company
  van either: a van with no counted driver is a hand-wave.
- Reopened (user, 2026-11-16): drivers and company vans, for road traffic, in [drivers-and-vans.md](drivers-and-vans.md).
- Agreed (user, 2026-11-14): every company site employs staff who must get there, as factories do ("they do need them
  and they need to get there, the only thing we dont have to do is drivers"). Being short costs something:
  - A depot short of mechanics services less, and the vehicles it skips wear twice as fast.
  - A station, airport or dock short of staff loads and unloads slower.
  - A built HQ employs office staff. Stock leaves the HQ optional, so a company with no HQ has no office jobs.
- Factories already employ crews ([../peeps-industry.md](../peeps-industry.md)), and a short factory makes less.
  Stores have staff too ([town-needs-stores-and-house-set.md](town-needs-stores-and-house-set.md)): a petrol station 3,
  a service station 8, a village shop 4, soft, so an empty store still sells.

## Every site (defaults unless the user objects)

- Hired as a house's jobs, after industry jobs, like store staff, so a station never takes a factory's crew. They count
  in the site's town jobs.
- Peeps reach a site as any workplace, walking or riding. A station whose catchment covers a depot or the HQ accepts
  passengers because it has jobs, as with an industry. A worker who rides to its own station is at work when it alights.
- Jobs follow the company's vehicles and buildings within a link check of a change (At once below). Workers past a
  smaller count are let go once it has held 3 peep days, and a removed or moved site lets its workers go at once, as a
  closed industry does.
- Saved, so a client that joins between a change and its count matches.
- A site not counted yet works as fully staffed, until the link check after its build. From then it works from its
  hires, so one out of reach of job seekers stays empty.
- A site whose workplace tile leaves it (a cut platform, a removed stop) lets its staff go and rehires at once, at half
  speed until they come in. Carrying the workers over would rewrite each one's work, place and commute (default,
  2026-11-15).

## Depots and hangars

- A depot employs 2 mechanics, plus 1 for every 5 vehicles based there, on day shifts.
- Where a vehicle is based: a line vehicle at the depots its line waits in, the line's vehicles split evenly over them
  in index order. Any other vehicle, or one whose line has no measured depot yet, at the last depot it was built in or
  entered. A vehicle the player stopped counts nowhere. Aircraft are based at hangars by the same rule, built with the
  airports.
- A short depot services the share of visits its mechanics on shift cover. Each visit adds the filled share to the
  depot's credit, and a visit services when the credit reaches 1, so a half-staffed depot services every other visit,
  the same
  on every client. A skipped vehicle stays overdue, wears twice as fast, and tries again at its next visit. It looks
  for a depot again only after one more service interval, so an empty depot doesn't pull it back every round. Order
  and line depot visits still count as visits.
- Depot window, one line under the vehicles: "Mechanics: 3 of 6   3 local  0 ride in". Tooltip: "Services 1 in 2
  visits, 14 vehicles based here".

## Stations, airports and docks

- A station employs staff only while a vehicle's orders stop there (a via order doesn't count). One station is one
  workplace, its facilities summed.
- An airport's hangar mechanics, 2 plus 1 for every 5 aircraft based there, join the airport's workplace. Its filled
  share sets both its loading speed and its hangar's share of serviced visits (default, 2026-11-14).
- Day staff: 2 per rail platform track, 1 per road stop tile past the first (a lone kerbside stop has none), 6 per
  dock, 1 per airport tile, heliports included.
- Night staff: a third of the day staff, rounded up, when a vehicle serving the station runs at 02:00 (its line's
  window holds 02:00, or it has no line).
- A short station loads and unloads at 50% plus 50% of the shift's filled share, passengers and freight alike, so an
  empty one runs at half speed.
- Station window, one line: "Staff: 6 of 12   4 local  2 ride in". Tooltip: "Loading at 75% speed, 12 for 3
  platforms".

## Company HQ

- A built HQ employs 10 office staff plus 1 for every 10 vehicles the company runs, on day shifts. Short changes
  nothing, since stock hangs nothing on the HQ. An HQ with no staff at all makes no mail, as a house with no
  residents.
- The HQ stops making passengers out of nowhere, the last stock building that did. Peeps come to it as workers.
- Company window, one line under the HQ buttons: "HQ staff: 18 of 24   11 local  7 ride in".

## At once, not at midnight

- Raised (user, 2026-11-16): "can you also make it so everything we made to wait until the next day also applies
  immediattely, with similar measures (like informing of it in some window)?" The model is
  [jobs-online.md](jobs-online.md), which hires into an industry the moment a line or the industry starts.
- A site's jobs are counted again at the next link check (32 ticks) after something changes them: a depot, station
  or HQ built or moved, a vehicle bought, sold, started or based, an order added or removed, a line's window changed,
  a workplace tile moved.
- New openings hire at once through the online hire pass, job seekers only, from the homes within a walk of the site,
  then from those near the nearest stops of its reach groups. A hired peep at home before 13:00 comes in the same day.
  A new link that brings a short site into reach hires for it too.
- The staff line counts hired peeps not in yet apart, as the industry window does: "Staff: 9 of 12   4 local  2 ride
  in  3 not started yet".
- The filled share counts staff on site only (user, 2026-11-17: "if the employees are not at the airport ... can you
  really say loading speed is 100%?"). A shift under way counts each duty whose worker is at its post, so a new site
  loads at half speed until its first shift comes in. Between shifts the last one holds, counting who came in for it.
  The tooltips say "6 of 8 on shift here now", or "No shift under way, 7 of 8 came in for the last".
  Hired workers not yet in for a first shift read "not started yet", since "not here yet" read as absent from the site.
- Agreed (user, 2026-11-16): "be extremely fast to hire but be much more patient at firing", then "start building" on
  letting staff go only once a smaller count has held for a few days. Step 3 let them go at the next midnight, 2 to 3
  of 380 company workers a night on the standing save, mostly hired that day for a count that fell back.
- A site keeps its highest count of each of the last 3 peep days, for each shift, and at midnight lets go only the
  workers past the highest of them (3 days, default). So an order cut and put back, a vehicle serviced elsewhere, or a
  count that rose by day fires nobody, and a drop that holds lets its staff go on the third midnight.
- Staff past today's count stay on as filled, the share topping out at full. Hiring fills only up to today's count.
  The tooltip says when the extra leave: "4 leave in 2 days". A removed site still lets its staff go at once.

## Transport staff rebalance

Moved to [company-jobs-transport-staff.md](company-jobs-transport-staff.md): sources, counts and shifts of station,
airport and dock staff.

## Build order

1. Depots without drivers, short depots service less, HQ office jobs.
2. Stations, airports with their hangars, docks, and slower loading when short.

Both go in before play/ is refrozen, and the user checks them together.

- Built step 0 (2026-11-14, jgrpp f5814e0f9d, `XSLFI_PEEPS` 69, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md)): depots with drivers and mechanics, soft, since replaced by
  the rules above. On the standing save, 169 depots held 776 jobs (145 at night), 465 filled.
- Built step 1 (2026-11-14, jgrpp 70e8549661, `XSLFI_PEEPS` 70, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md)): depots keep only mechanics, a short depot services its share
  of visits, and HQs employ office staff. On the standing save a month in, 180 depots held 366 mechanic jobs, 189
  filled, each 2 plus 1 per 5 vehicles based there (101 in all). A depot at 1 of 2 serviced every other visit (credit
  0.5, then 0), and a refused vehicle stayed due, wore 10.9 to its depot mates' 7.6 over a peep day, and held its
  depot search for one interval. An empty depot serviced nothing. Company 3's HQ took 19 = 10 + 98/10 staff, a moved
  HQ filled its 13 jobs within a peep day of its first midnight (6 local, 7 riding in), and a bankruptcy let all go at
  once. HQs made no passengers, and mail only while staffed. A save between midnights reloads the same credits,
  refusals and staff.
- Built step 2 (2026-11-15, jgrpp bffc1e5bc4, `XSLFI_PEEPS` 72, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md)): stations, airports with their hangar mechanics and docks, as
  above. A month after loading the standing save, 15 stations held 179 jobs (50 at night), 167 filled; most AI bus
  stops are lone and employ nobody. A station of 2 platforms and 6 road stops took 9 by day and 3 at night, an airport
  12 for its tiles, 4 at night and 2 mechanics, a dock 6, and an airport no order stops at kept its 2 mechanics. A
  40-tick loading slice took 51 at 5 of 9 day staff and 80 empty, and a 1-tick one 2. Trains at an emptied station
  dwelt a median 81 ticks to 41 when staffed, and 321 to 121 at a load amount of 1. A hangar at half staff serviced
  every other visit and an empty one none. A line kept off 02:00 dropped its airports' night staff, 18 jobs to 14. An
  airport that lost its orders fell to its 2 mechanics at the next midnight, and a removed one let its 18 staff go at
  once. New airports serviced every visit before their first midnight (0 refused, 81 under step 1). A save between
  midnights reloads the same counts. Cutting the workplace platform moved the workplace at once and let its staff go.
  It refilled by the next morning. The 16-month bench took 6.85 s against 6.97 s for its base peeps build,
  alternated. Its new map has no companies, so it shows only that the step costs nothing unused.
- Built step 3 (2026-11-16, jgrpp da3d0fb901, `XSLFI_PEEPS` 73, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md) At once): counts follow changes within a link check, drops wait
  for midnight. On the standing save a road depot built at 10:00 near homes hired its 2 by 10:02, 1 in by 13:00 and
  both by the next morning, and one out of reach stayed at 0 of 2 for 3 days. An order to a new station hired its 3 at
  once, 2 in by 13:00. A station's only order cut and put back, or its only vehicle stopped and started, within the
  hour fired nobody. A cut that stood showed "10 leave at midnight" and they left then. A new HQ hired 11 within 2
  minutes, all in by 13:00, a moved one rehired its 20 at once, and a cut workplace platform its 12. A plane line
  reaching an empty depot hired its 2 at once. An autosave with marks pending reloads to the same peeps digest. With
  the 4 AIs playing, 2 to 3 of 380 company workers left at each midnight, and recounts peaked at 162 us a link check
  against the save's 1.8 ms peak tick. 200 order edits in one tick cost one 34 us recount. The 16-month bench took
  7.17 s against 7.09 s for bffc1e5bc4, alternated 3 times, within its spread.
- Built step 4 (2026-11-16, jgrpp 09abef93bf, `XSLFI_PEEPS` 75, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md) At once): staff past a smaller count leave once it has held 3
  peep days. On the old ai4sets.sav a station whose 4 vehicles all stopped kept its 10 staff, "10 leave in 3 days", then
  2, then 1, and let them go on the third midnight. A line kept off 02:00 let its station's 3 night staff go the same
  way while the day staff stayed. A station's only vehicle stopped and started within the hour, or stopped each night
  22:00 to 08:00 for 4 days, kept its 10 with no hire. A depot sold down from 10 vehicles to 5 and then 0 a day apart
  went from 4 staff to 3 and then 2 on the next 2 midnights. A bulldozed depot let its staff go at once, and a moved HQ
  rehired its 19 and a cut workplace platform its 12 at once. Every share stayed at most full. With the 4 AIs playing,
  4 of 380 company workers left over 7 midnights, against 10 for da3d0fb901 on the same run. A save mid-window loads
  to the same peeps digest (the old save is `git show 50248ba:tools/testbase/ai4sets.sav`). On standing.sav a
  16-month sync test stayed in sync and month 16 matched 4058561d5f's figures, and the bench took 20.4, 19.6 and
  10.2 s against 21.7, 20.1 and 15.8 s for 4058561d5f, alternated on a loaded machine.
- Built step 5A (2026-11-17, jgrpp 6c0521c6e8, `XSLFI_PEEPS` 80, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md) Rosters): the roster core on today's counts, each count's jobs
  taken as posts. Defaults: a worker wakes 4 hours before its duty and leaves by a walk plus 10 minutes or a ride
  with its leg counted twice plus 45 minutes; a rest day plans a free day 1 to 3 hours after the roster day opens;
  outings end 3 hours before the next duty, and one home after its duty started misses it. The 3-day keep holds the
  whole team as one count. A depot is a roster of no posts, so its team of 2 works 1 duty a day. A change to the
  hours, duties or team takes the first roster day opening at least 4 hours on, so no worker's plan goes stale, and turns the new rota
  so the fewest workers start within 11 hours of their last duty or work more than 5 days running. Two months into the seed 3 standing save the 6 PeepsAI stations
  held 36 jobs (teams of 6 for 2 shifts of 2 posts), 16 filled, against 12 and 8 for d5a8b0a9b4; depots kept 85
  jobs, 68 filled. 154 roster duties began on time and 5 late by 10 minutes, with 126 rest days and 3 missed duties
  a month. Employer drives rose from 12 to 26 a month, 12 of them roster trips with no service at their hour. Two
  stations stayed at 2 of 6, as at 2 of 2 before, so loading there ran at 75%. Line 24's window moved to 04:00-23:30
  at 10:00: the line took it on day 26 at 06:00, day 26 kept its 06:00 and 14:00 duties, its slots grew to 9 and
  hired at once, and day 27 ran 04:00, 10:30 and 17:00 fully filled, with day 26's 14:00-22:00 pair resting where a
  plain turn put them on at 04:00. A save from day 26 at 08:00 reloads to the same roster, and a joined client stays
  in sync through two window changes. A 16-month sync test on standing.sav stayed in sync, and the bench took 9.9
  and 9.9 s against 11.0 and 8.5 s for 8360d926fd, alternated on a loaded machine, with the same peeps figures.
- Built step 5B (2026-11-17, jgrpp a4344330a9 and 9715406885, `XSLFI_PEEPS` 81, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md) Stations): fixed posts and heads from the last day's traffic on
  the rosters. By the rule a 2-platform station of 1,500 passengers a day open 05:00-23:00 holds 14, and a 2-stand
  airport of 600 a day on 2 shifts holds 165. Two months into the seed 3 standing save the 6 PeepsAI rail stations,
  1 platform each, went from 36 jobs to 28 (16 filled to 14): the busiest handled 243 passengers a day, 1 post and 2
  heads, a team of 5 for 2 shifts. Every lone truck and bus stop of the 3 PeepsAI companies stayed at 0 jobs, where
  heads for freight had first given 3 of them 1 head each for 6 to 35 t a day. Depots kept 85 jobs, 68 filled. A
  `peeps_paxline` airport of 2 stands went from 53 jobs to 70 (16 posts on 3 shifts plus 2 mechanics), all filled.
  Its planes fly but carried nobody in 3 months, so the per-passenger rate is unchecked on a live airport. A pair of
  them at 380,294 and 384,406 with no other line near hired nobody of 70 in 3 months, since a site hires only job
  seekers within walk or ride of it. A heliport counts 2
  posts, a modular airport with 2 runways and 2 stands 17, a third runway of 2 tiles none and of 4 tiles 1 more. A
  v80 save loads and recounts at the first link check. A 16-month sync test stayed in sync, and the bench took
  8.1 and 8.1 s against 7.6 and 8.3 s for 6c0521c6e8, alternated on a loaded machine, with the same peeps figures.
- Built staff on site (2026-11-17, jgrpp 4282e6a372, `XSLFI_PEEPS` 87, code in
  [../peeps-company-jobs.md](../peeps-company-jobs.md)): the share counts staff at their posts, and a short team's
  empty seats spread over the shifts. On the standing save a `peeps_paxline` airport of 93 workers for 126 seats ran
  17 to 22 of 30 duties a shift through a replayed day, where its 22:00 shift had run 6 of 29 before the spread. Steel
  mill 15 holds 300 of 300, its 06:00 shift 8 of 72 since PeepsAI runs no bus before 06:00. A 16-month sync test
  stayed in sync, and the bench took 7.1 and 7.3 s against 7.3 and 7.6 s for fe35bd5a8f.
