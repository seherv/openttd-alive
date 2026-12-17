# Transport staff rebalance

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.
Part of [company-jobs.md](company-jobs.md): the site rules and build order stay there.

- Raised (user, 2026-11-16): "transportation related industries need more workers (stations need ticketing staff,
  airports need ticketing, customer service, ground crew, air control, etc)... we're rebalancing a few stuff".
- Before it, a station of 2 platforms and 6 road stops held 9 and a small airport 12 plus 2 mechanics, sized by tiles
  alone, while industries hold real plant crews ([job-scale.md](job-scale.md): coal mine 120, steel mill 300).
- Picked (user, 2026-11-16, "b is great"): a fixed part per facility, plus ticketing and service per passenger
  handled a day, plus freight handling per tonne. The Company vans session agreed, and the airport terminal session
  leaves the per-piece counts to this rebalance.
- Crew who travel with a vehicle (pilots, cabin crew, conductors, deckhands) are drivers, hired and carried as drivers
  ([drivers-and-vans.md](drivers-and-vans.md)). Ground crew, ticketing, tower and fire crews are site staff.

## Sources

- Airports employ about 950 on site per million passengers a year (ACI Europe), a passenger counted on and off. Of
  them the operator holds 22%, ground handling 18%, airline crew 18%, retail 10%, security 7%, customs 4%,
  maintenance 4%, cleaning 3%, air traffic control 2%. Leaving out crew (drivers), maintenance (mechanics) and retail
  leaves about 540 per million, 1 per 5 passengers handled a day.
- A small tower runs 2 controllers a shift (the US floor for small towers). An ICAO category 6 or 7 fire station
  runs 2 engines, about 6 firefighters a shift (my estimate, 3 to an engine).
- German stations see about 20 million travellers and visitors a day at 5,400 stations (DB Station&Service), most of
  them unstaffed halts. My estimate for a staffed station of 1,000 a day is a ticket office and a cleaner on 2
  shifts, about 1 per 200 handled a day, and bigger ones less per head.
- Spanish ports move about 550 million tonnes a year with about 6,500 stevedores, about 1 per 230 t a day. Air cargo
  is handled piece by piece, about 1 worker per tonne a day (my estimate).

## Counts (defaults, 2026-11-16)

- Every station counts the passengers boarded plus let off, and the tonnes loaded plus unloaded, mail included by
  weight, over each peep day, saved. The counts below use the last whole day, so the per-passenger part changes at
  midnight, hires at once, and drops through the 3-day keep. A new station starts from its fixed part.
- Fixed parts are posts, each covered on every shift by the rosters below. Rail: 1 per platform track (platform staff
  and dispatch). Road: 1 per stop tile past the first, so a lone kerbside stop stays unstaffed. Docks: 2 per dock.
  Airports: a tower of 2 controllers and a fire crew of 6, plus 4 ground crew per stand. A classic airport's stands
  are its terminals and helipads. A modular airport's stands are its stand pieces, its tower comes with its first
  terminal, and each runway past the first adds 1 controller. A heliport has 2 posts in all.
- Headcounts on top: 1 per 200 passengers handled a day at rail stations, docks and road stations of 2 or more stop
  tiles. 1 per 5 passengers handled a day at airports, for check-in, security, information, cleaning and customs.
  Freight 1 per 230 t a day loaded or unloaded from trains, road vehicles and ships, and 1 per tonne a day from
  aircraft, mail included. Each part rounds up.
- The hangar mechanics stay at 2 plus 1 per 5 aircraft based there.
- Short staff slow loading at 50% plus 50% of the shift's filled share, as before. The user kept industries' straight
  output line ([job-scale.md](job-scale.md) Round 6), so loading stays a straight line too.
- Picked at build (2026-11-17), for the user to check: a transfer counts twice, let off and boarded again. A road
  vehicle's passengers and freight count at any station past a lone stop, a rail station's lone bus stop included.
  A lone road stop with nothing else takes no heads, freight included, since the driver or the plant's own crew
  loads there, so a remote mine's one truck stop never waits on staff nobody lives near enough to fill (changed at
  the merge from heads for its freight). A station takes heads only while an order stops there,
  as its posts. A modular airport's fire crew comes with its tower at the first terminal, and its extra controllers
  only with a tower. Heliport means the single-tile heliport; a helidepot or helistation is an airport whose
  helipads are its stands. A modular hangar piece employs nobody until its hangar gets mechanics.

## Shifts

- Raised (user, 2026-11-16): "these transportation jobs usually have lots of shifts because nobody can drive a
  vehicle or staff a station for 18 hours straight", and pilots must count (they are drivers).
- A day job was one peep who covers a post 06:00 to 22:00 every day of the week, so the fixed parts above are posts,
  not people. The per-passenger and per-tonne rates come from headcounts.
- Directions: A, 1 person per 6 hours a post is open a day, as drivers had, everyone still commuting in the morning or
  at night. B, real rosters, each worker on a shift with rest days.
- Picked (user, 2026-11-16): B. The user asked for "the most realistic one that still keeps things fun, no matter
  the amount of work it takes" and took my recommendation. Both give about the same headcount. B puts the commutes
  at shift changes, so early staff need the first services and late staff a ride home after the last, a short shift
  slows loading only in its own hours, and drivers change at relief stops when their duty ends.
- A site is open its serving lines' windows, 24 hours with a vehicle that has no line. Its day splits into the fewest
  equal shifts of at most 9.5 hours from its opening: 05:00 to 23:00 runs 05:00 to 14:00 and 14:00 to 23:00, all day
  runs 06:00, 14:00 and 22:00. A shift starting from 20:00 to 03:59 is a night shift.
- Each post needs one worker on each shift. Rest days are pooled over the site's team: it needs 7/5 of its post
  shifts a day, rounded up once, and its rota gives each worker 2 rest days a week so every day covers every post.
  The per-passenger and per-tonne headcounts join the rota split evenly over the shifts.
- A worker leaves home to arrive by its shift's start and goes home at its end. On a rest day it plans a day off.
  When no service runs at its hour, it falls back to the employer drive night workers get, which the vans make real.
- The staff line shows each shift's filled share, and a short shift slows loading during its hours only.
- Drivers take the same rosters (sent to the vans session): duties of at most 9.5 hours over the vehicle's window,
  pooled rest days at the depot, the change at a relief stop.
- Depot mechanics take the same rosters over their depot's open hours, its vehicles' line windows, 24 hours with one
  that has no line (default, 2026-11-16). HQ offices keep office hours on weekdays. A site with several windows is open
  from the earliest opening to the latest close.
- Industries that run round the clock or in two shifts take the same rosters, welcomed by the user 2026-11-16
  ([industry-shifts.md](industry-shifts.md)).
