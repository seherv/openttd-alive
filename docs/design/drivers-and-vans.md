# Drivers and company vans

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Read before changing who drives a company's vehicles, or anything the game drives on the roads by itself.

Other pages of this design:
- [drivers-van-windows.md](drivers-van-windows.md): van windows and a vehicle with no driver yet (the picked UI).
- [drivers-build-order.md](drivers-build-order.md): the build order, the steps as built, their measurements, and the
  open questions after them (step 3 measured the round timing there).
- [drivers-round-2-fixes.md](drivers-round-2-fixes.md): round 2 fixes merged, holiday cover, junction turns, van planner.

## Raised (user, 2026-11-16)

Reopens the 2026-11-14 call in [company-jobs.md](company-jobs.md) (no drivers, no van) for road traffic: "i want the
cities to have a bit more of road traffic (even if insignificant, but this is a start)".

- Company vans are free and come with each depot, not listed in it. A van picks a driver up at home, takes them to the
  depot that has their bus, and takes them home after the shift. Drivers never have a problem getting to work.
- A driver may relieve another on a running vehicle, as real operators do, if that makes things easier.
- Each new vehicle force-hires its drivers at once, from anywhere in the world if it must, but near enough for a van.
- Pilots may need more thought. If a van ride takes a whole day, the van could take them to the nearest airport and
  they deadhead over the network.
- Drivers are mandatory, so a depot or a bus force-hires someone. Hiring a whole town is near impossible (500 buses in
  a town of 500), but it stays a softish limit, a reminder that the game is about people.

## Round 1 attack (2026-11-16)

- The 2026-11-14 reasons were that drivers brought back the depot reach problem, and that a van with no counted driver
  was a hand-wave. The van answers the first. "A depot force-hires someone" reads as the van's own driver, which would
  answer the second (asked below).
- The limit never bites. On the standing save 71k of 125k job seekers have no job, so force-hiring never runs dry.
  Drivers are a count plus the vans, and the reminder comes from what shows (the van, the named driver), not from a
  shortage.
- A van is the first road vehicle the game drives by itself. The peeps side fits: a driver is a company job hired by
  the online pass, and the van is the employer ride night workers already get ([night-shifts.md](night-shifts.md)),
  made visible. The engine side fights it: every path that lists, counts, charges, breaks down, services, replaces,
  crashes or hands a company's vehicles to scripts must skip a van, about 20 places. Private cars
  ([roads-town-streets.md](roads-town-streets.md)) would later reuse the same work.
- Drawn on each client like walkers, a van would cost little, but it would pass through buses and never queue, so it
  adds no traffic. A real road vehicle is my pick.
- Traffic shape: vans run at shift changes, near depots and relief stops, not across every street. Company 3 alone
  runs 98 vehicles, so about 600 van trips a peep day at 3 shifts and 2 trips each. Peaks and path cost get measured
  at build.
- Deadheading is not needed. A van covers about 44 tiles a peep hour on a 50 km/h street and twice that on open road,
  so a whole day's ride means a home 1000 tiles or more away, which nearest-first hiring never picks while seekers
  abound. Riding the network would bring back the reach problem and the planner.
- The relief idea is what makes trains, ships and planes work: their depots and hangars often sit off the road, and
  their stations rarely do.

## Round 1 directions: where a shift changes

- A, at the depot. Every shift starts and ends at the vehicle's depot. A later shift changes on board wherever the
  vehicle is, so its driver reaches a depot the bus is not at.
- B, at a relief stop. The first shift starts at the depot. Later shifts change at the relief stop, the stopping
  station in the vehicle's orders nearest its depot, and they swap during the dwell. Every mode works the same way.
- C, ride the network. The van takes a driver to the nearest company stop and they ride on. It brings back network
  reach, the reason drivers went on 2026-11-14.

## Round 2 (user, 2026-11-16)

- "absolutely make the vans real traffic, that's the entire point of this. if there's no traffic i'd skip the
  complexity of this."
- The game plans each van's route, and the van shows it as orders: "1. Pick up Driver A, 2. Pick up Driver B, 3. Drop
  at depot". The player cannot change them.
- Vans stay out of the views of the player's own vehicles, and never look like a vehicle for sale. "the company pulls
  these vans out of thin air, this is not what the game is about (yet? maybe it ends up being fun in the future?)"
- Vans are unlimited, "even if it's 1 private van per driver". Lines start at any hour, so vans may go out really
  early and in big numbers. Service breaks only when calamity hits, while the vans still exist softly.

## Agreed (user, 2026-11-16)

- Vans are real road vehicles that queue, block and jam. With no traffic the feature is not worth building.
- B: the first shift of the day starts at the depot, later shifts change at the relief stop.
- A depot hires a counted van crew (round 1, 2a), and vans are unlimited.

## Round 3 (user, 2026-11-16)

- Every van is visible, with no hidden ride anywhere. "if we want to prepare for catastrophe then we can overhire
  drivers and vans, it's fine if there are 5% of driver surplus sitting at the depot doing absolutely nothing."
- "in the extreme case of unsolvable stranding, i guess drivers could walk to their depot too, even if that means the
  buses are super late and the company rating tanks." A chaotic run that removes every road still shows chaos.
- Picked: round 2 1A, the normal vehicle window cut down with a Route button, and 2a, a new bus waits for its driver.
  Standby drivers could cover new buses later, but the user likes seeing the people.
- "do make it clear in the ui when buses don't have drivers yet, let the player know it's being taken care of"

One day at Nordring depot:

```
04:10  van leaves Nordring depot: pick up Ana Weber, Ben Kraus, Mia Braun, back by 04:55
04:20  a second van: 6 drivers from Oststadt, back by 05:15
05:30  buses 14 to 22 leave the depot with them
13:05  a van takes 5 relief drivers to Hauptplatz, dropped by 13:35
13:42  bus 14 stops at Hauptplatz: Ben takes the wheel, Ana waits at the stop
14:10  a van collects the 5 off-duty drivers at Hauptplatz and drops them home
```

## Round 4: crew per duty (2026-11-16)

The user asked that pilots count. Real figures from the staffing session: every commercial flight carries 2 pilots,
EASA requires 1 cabin crew per 50 seats, and Ryanair and easyJet staff about 9 to 12 pilots and 20 cabin crew per
narrowbody. Proposed crew per duty, my pick:

- Bus, tram, lorry and freight train: 1 driver.
- Plane: 2 pilots plus 1 cabin crew per 50 seats. An all-day 180-seat plane comes to 8.4 pilots and 16.8 cabin crew
  on the rota, near the airlines' figures.
- Passenger train: 1 driver plus 1 conductor per 200 seats past the first 200 (my estimate, regional trains often
  run driver only, an ICE carries a train manager and attendants).
- Ship: 2 plus 1 deckhand per 100 passengers or 1,000 t of cargo (my estimate).
- Agreed (user, 2026-11-16): these counts.

## Defaults unless the user objects

- Drivers take the station staff rosters ([company-jobs.md](company-jobs.md) Shifts, picked by the user through that
  session, 2026-11-16). A vehicle's window splits into the fewest equal duties of at most 9.5 hours from its first
  departure: 05:00 to 23:00 runs 05-14 and 14-23, a vehicle with no line 06, 14 and 22. A depot hires 7/5 of its
  duties a day, rounded up once over the depot, so every driver gets 2 rest days a week. A 05:00 to 23:00 bus comes
  to 2.8 drivers. The rota picks each day's driver for each duty, so the tooltip names the driver.
- The next driver takes over at the relief stop visit nearest the duty's end, so a duty can run up to half a round
  trip under or over 9 hours. A vehicle with no line changes at its first relief stop visit after the end.
- A driver books a summer stay only while a standby at their depot is free to cover it (default).
- Hired at once when a vehicle is bought or started, or its line window grows. Job seekers first, from the homes
  nearest the relief stop with a road to it, in any town, then house, store and company workers. Never an industry
  crew. A smaller count lets drivers go by the company jobs rule (step 4 there keeps each shift's highest count of
  the last 3 peep days).
- Rounds, per depot: drivers bound for one place within 30 minutes of each other share vans of 8 seats. A van picks
  up the farthest first and works back toward where they go. A round home collects the drivers who finish at one
  place within 30 minutes and drops them nearest first. Vans are unlimited.
- A round is timed at 26 road tiles a peep hour along the road the van drives, to arrive 30 minutes before the
  departure or relief it serves, so vans go out early (step 3 measured it, in [drivers-build-order.md](drivers-build-order.md)).
- At each home the van stops on the road for a peep minute, blocking its lane as any stop does. A driver whose home
  has no road beside it walks to the nearest road tile the van reaches.
- The driver is seen leaving home and getting in (user, 2026-12-08): during the halt its figure walks out of its door
  to the van's side door, and at a drop-off beside home from the van to its door. A driver waiting at a stop stands
  at the kerb where its walk ended and steps in from there. The game boards a driver as the van halts, as before, and
  the step fills the halt. A driver who walks up to a van about to leave holds it one more minute for its step.
- Vans start and end at the vehicle's depot when it is a road depot, else at the road tile nearest that depot, where
  they appear and vanish. A van exists only while it drives.
- Standby: each depot hires 5% more drivers per duty on top of the rota, rounded up, who ride the same rounds and wait at the depot. A
  first driver who is late hands their vehicle to a standby. New buses wait for their own driver.
- Calamity: a van held in a jam delays its drivers. A late relief means the old driver works on, and a late first
  driver with no standby left means the vehicle waits in its depot. A van that finds no road after a cut gives up, and
  its drivers walk in, shown as walkers. A driver who cannot walk there either is let go and a reachable one hired.
  With nobody reachable, the vehicle stays in its depot and says so.
- A van is free: no price, no running cost, no breakdowns, no servicing, no lost news, never hit at a level crossing.
  It shows in no vehicle list, group or depot window, and counts toward no vehicle limit, company vehicle count or HQ
  staff. Scripts never see it. It cannot be sold, cloned, ordered or stopped.
- Its look is a white crew minibus with a band in the company colour, its own engine and art, never in the buy list,
  autoreplace or templates, and unlike anything for sale.
- The van crew is one van driver per van out at the depot's busiest minute of the last day, hired as drivers are and
  never late. The depot's staff tooltip counts them.
- Night workers' employer lift ([night-shifts.md](night-shifts.md)) carries house and industry workers, not drivers,
  and stays as it is.
- An industry's hire pass and its 10-day switch never take company staff, drivers or others (user, 2026-11-16,
  [job-scale.md](job-scale.md)). Built 2026-11-17, before step 2, in [peeps-industry.md](../peeps-industry.md).
- Crew on board (pilots, cabin crew, conductors, deckhands) are per vehicle and hired as drivers, how many a duty is
  agreed in Round 4. Ground crew, ticketing, air traffic control and fire crews are station staff
  ([company-jobs.md](company-jobs.md), agreed with that session 2026-11-16).
- Mechanics keep their walk or ride reach, so a remote yard still services less. Vans carry drivers only.
