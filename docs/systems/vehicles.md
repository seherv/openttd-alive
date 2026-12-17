# Vehicles and drivers: current rules

Our vehicle sets, their money, wear, company fuel, the drivers who crew vehicles, the vans that carry them, and the
jobs a company's buildings give. The decision pages at the end give the reasons and lose to this page where they
disagree.

Amounts are euros as the game shows them (`figures.py` prints the same numbers in pounds). A day is a peep day.

## The roster

- One roster, all for sale from the first day of any game, never expiring. Exceptions are the L0 maglev (from
  2030-01-01) and the big bus (off sale from 2035). A vehicle's real-world country never decides a pick.
- No base game vehicle is sold in any mode (user, 2026-10-20). Each set disables the base game's items. A vehicle an old
  save runs keeps running.
- A model dropped from sale stays in its set, unsold, so saves that run it load (city bus, BR 67, Flirt). Never reuse
  or delete an item ID.
- Freight vehicles go by cargo kind (box, tanker, hopper, flatbed, livestock, fridge box, fridge tanker). A body refits
  to every cargo of its kind.
- Cargo ages 28 times slower. A bag of mail weighs 12.5 kg.
- Code: `docs/sets-vehicles.md`. `tools/vehiclesets/figures.py` prints every figure.

## Money

- A price and a running cost follow a vehicle's real class, size and working life, never its cargo's pay (user,
  2026-10-20). Real proportions hold inside a mode. An 8 hour working day only sets each mode's level.
- Levels against road (1.0) are rail 0.54, tram 0.42, ship 0.83 and air 0.14. The real order of what moving a tonne
  costs holds (ships, trains, semis, light trucks and vans, planes), not strictly.
- A vehicle is weighed by what it is and does, never by payback alone (user, 2026-10-20).
- Every class has a real working life, which the set gives each vehicle. A semi is a tractor (7 years) and a trailer
  (13 to 18).
- A set's running is the figure's running less a typical year's fuel. One fare pays every passenger mode.
- Code: `docs/sets-vehicles.md` Money, `docs/peeps-fuel.md` Sets.

## Road vehicles and trams

- The parcel van carries 1 t (80 bags of mail, or medicine) at 130 km/h for 3,950. Seven light trucks carry 3 t at
  130 km/h for 6,590 to 9,590. Seven semis carry what 40 t leaves, at 110 km/h, for 13,300 to 16,900.
- Light trucks are the grocery truck (four foods), box, fuel tanker, milk tanker, livestock, tipper and flatbed. Semis
  are the curtainsider, reefer, multi-temperature reefer (four foods), fuel tank, milk tank, tipper and flatbed.
- Articulated vehicles (semis, the grocery truck, the multi-temperature reefer) use drive-through stops only. Length
  shows size, in eighths of a tile: van 4, light truck 6, bus 8, semi 11.
- Buses are the big bus (72 seats, 110 km/h, 32,400), the electric bus and the coach (40 seats, 130 km/h, 33,500). The
  city bus is no longer sold (user, 2026-10-29). Big bus and coach take a full tile like it did.
- The Twinhills tram seats 140 (a 4-car coupling seats 280), the mail tram carries 240 bags, both at 70 km/h. A freight
  tram sells as 1 to 4 cars of 3 t behind one driver, one entry for each count.
- A road vehicle takes the quickest way by each road's speed limit and its own top speed, traffic left out (user,
  2026-12-16). A depot search still counts tiles, so its service range holds.
- Code: `docs/sets-vehicles.md` vehicleset/, `DrivingTimeCost` in `jgrpp/src/pathfinder/yapf/yapf_road.cpp`.

## Trains and track

- Gravita, light freight, 100 km/h, 124,000. Lint, the one local unit, 146 seats, 120 km/h, 241,000. Taurus, heavy
  freight and coaches, 8,600 hp, 230 km/h, 209,000. Coach 70 seats, mail coach 2,000 bags.
- Wagons carry 25 t, 25,000 L or 250 crates at 120 km/h.
- Fixed trains couple to their own kind only. ICE 3 is 4 cars (217 seats, 330 km/h) and two sets make the real train
  (user, 2026-11-12). Transrapid is 464 seats at 431 km/h. The L0 is 1,000 seats at 500 km/h, 8 tiles, from 2030.
- One track type (user, 2026-11-12). Every engine but the maglevs runs on electrified rail, diesels too, so plain rail
  leaves the build menu. It costs what plain rail did, 150 a tile. Wagons keep plain rail. Maglevs use maglev track.
- Replace fleet moves a train of a dropped model to the sold model nearest its top speed. It refuses while the line's
  track or depots are not wired.
- Code: `docs/sets-vehicles.md` trainset/, `docs/line-replace.md`.

## Ships and aircraft

- Ships come from Squid Ate FISH and SHARK. They hold their speed at any load, and sea-only hulls run at 0.7 of it on
  canals.
- Aircraft are all World Airliners. The smallest is the 48 seat ATR 42-300, so islands keep flights (user,
  2026-10-20). Then the Embraer 190 (114), A320 (180) and A330 (335). The A330 and 747 need
  a city airport. Freighters are the ATR 42-300F and the 747-400 BCF (113 t). Airliners carry mail in the hold.
- Freighters take every cargo but passengers, never fuel, oil, coal, ore, sand, grain, beans, slop or wood. Running
  cost follows the flight phase, 100% climbing down to 37% parked.
- Code: `docs/sets-vehicles.md` shipset/ and aircraftset/.

## Electric bus

- A 12 m battery city bus, 60 seats, 110 km/h, 37,900, sold from the start. It costs more than the big bus and runs
  cheaper, on 130 kWh per 100 km against 41 L of diesel. Its life is 15 years against 14.
- The big bus goes off sale in 2035 (Regulation (EU) 2024/1610), so from then a town line's new buses are electric.
  Coaches are exempt. A `peeps_off_sale/<year>` badge carries such a law and overrides the expiry settings. Running
  buses keep going.
- Its default service interval falls due within 12 peep hours of running, 9 days at day length 28, 2 at 76, at least
  1. The charge is the service visit, with no range count. Its wear doubles only once the company interval has also
  run out.
- Code: `docs/peeps-fuel.md` Buy window.

## Curves and slopes (user, 2026-10-29)

- Bends and hills cost less speed than in the base game. The steepness settings stay in each game.
- Original road model: a turn step takes an eighth of the speed and an uphill step keeps 244/256, both cut again.
- Realistic road model: a curve holds a vehicle to 7/8 of its top speed or the road's limit.
- Trains: each curve limit is 1.25 times the base game's. Close bends cap at 110 km/h and a 90 degree turn at 76. One
  bend each way is a lane change and costs nothing.
- Code: `EaseCurveSpeedLimit` in `jgrpp/src/train.h`, `jgrpp/src/roadveh_cmd.cpp`.

## Vehicle wear

- A vehicle part counts the days it ran, twice while its service is overdue. Stopped, waiting in a depot, held in its
  base depot short of drivers or at a shut door, it wears nothing and pays no running cost (user, 2026-12-17).
- Running cost is the cost new times 1 plus the square of days worked over half the model's life, at most double. A
  bus of a 12 year life serviced on time reads +44% after 4 years.
- Breakdowns, repairs and reliability are gone. Servicing stays.
- Autorenew renews a vehicle at its next depot visit once its wear reaches the company's share, default +100%.
- The vehicle window reads `Running Cost: €10,100/yr (+44% wear)`. The list sorts by wear. No news.
- Code: `Vehicle::GetWearShare` in `jgrpp/src/vehicle.cpp`, `docs/peeps-code.md` Money and wear.

## Company fuel

- Fuel only saves running cost, never a requirement, since every place sells fuel (user, 2026-10-09). It is charged by
  distance as its own finances row.
- Prices a thousand litres or MWh at 2020 and medium running costs are
  diesel and petrol 1,100, jet 600, marine 400, power 120. Every price follows the Running costs difficulty as running
  costs do, 0.75 at the default low (user, 2026-12-10).
- Every depot has a tank, and an airport's fuel farms one pool. Road and tram depots 50,000 L, rail 150,000 L, ship
  300,000 L, each farm 1,000,000 L (user, 2026-11-17).
- Fuel (`PETR`) delivered to the company's own station fills its tanks in the catchment, unpaid, since the saving is
  the reward. Stores there take their own stock first, then the tanks share by need with the other takers up to their
  target (their fuel's days of use), then top up to full, lowest against its line first. The rest sells as before.
- A vehicle fills at every depot visit, a plane at its airport's farms. It burns that first, then buys at the market
  price. A van never fills.
- Coal a company delivers to a power station makes power credit for it there, 2.5 kWh a kg, up to 500 MWh. A depot is
  on a station's grid within 128 tiles. Electric vehicles draw it at depot visits, nearest first, and buy the rest.
  A credit's average draw sets what its mines are asked, like a tank's use.
- One market factor, 0.7 to 1.5, moves the liquid prices for every company. Its monthly target is the square root of
  the last 3 months' burn over supply, and it moves by at most a tenth of itself. Supply is 750 L of fuel for 1,000 L
  of oil handed to a refinery. Residents and vans stay out of the burn.
- Shown: a tank bar and `Power:` line in the depot window, credits in the power station window, the diesel price in
  finances, and news when the price moves a tenth.
- Code: `docs/peeps-fuel.md`.

## Drivers

- Every vehicle needs drivers, hired at once, job seekers first from homes within 48 tiles of its depot and relief stop
  in any town, never an industry crew.
- Crew per duty (user, 2026-11-16). Bus, tram, lorry, freight train 1. Plane 2 pilots and 1 cabin crew per 50 seats.
  Passenger train 1 driver and 1 conductor per 200 seats past 200. Ship 2 and 1 deckhand per 100 passengers
  or 1,000 t.
- A vehicle's window splits into the fewest equal duties of at most 9.5 hours. A depot hires 7/5 of its duties a day,
  rounded up once, so each driver gets 2 rest days a week, plus a standby per 20 duties, rounded up.
- The first shift starts at the depot. Later shifts change at the relief stop, the stopping station nearest the depot,
  at the visit nearest the duty's end.
- A standby takes an away driver's duty. A holiday books only while a free standby covers every duty it frees, and a
  cover is sent 24 hours ahead (user, 2026-11-19). A late first driver hands the vehicle to a standby.
- A new vehicle waits for its own driver. One with nobody aboard never runs, and one whose base hires nobody drives to
  its depot empty.
- Overnight handover (user, 2026-11-17 and 2026-11-19). A line vehicle that waits over an hour at its terminus past its
  window lets its riders off, and its driver goes home from the stop when the whole next crew is set to come. The
  check runs every 10 minutes.
- A waiting vehicle says why: `Waiting for driver, van due by 05:12`, `next shift 14:00` or `late, still at home`. It is
  orange once its shift is under way or after a cut, red `No driver can reach this depot` when nobody can. Its
  window's view shows the driver's home, then follows the van bringing them (user, 2026-12-16).
- A vehicle's Drivers window lists its shifts of the coming day: who drives, their town and what they do now.
- Code: `docs/peeps-drivers.md`.

## Company vans

- A van is a real road vehicle, a white crew minibus with a company colour band. It queues, blocks and jams with other
  traffic, and exists only while it drives (user, 2026-11-16). Vans are unlimited.
- It is free. No price, running cost, breakdowns, servicing or news. It is in no vehicle list, group or depot window,
  and counts toward no limit. It cannot be sold, cloned, ordered or stopped.
- Rounds are planned per depot 3 hours ahead. Drivers bound for one place within 30 minutes of each other share an
  8 seat van, farthest first, arriving 30 minutes before the departure or relief. A leg is timed by
  the speed limits of its roads, plus a tenth and a fixed allowance for starting and stopping. Home rounds collect
  drivers finishing at one place within 30 minutes.
- At each home the van halts on the road a peep minute and blocks its lane. The driver is seen walking from its door to
  the van. A van turns at a junction. A driver whose walk is shorter than the ride walks.
- Code: `docs/peeps-vans.md`.

## Private cars

- Some adults own a car: 1 in 20 in a city, 3 in 20 in a town, 5 in 20 in a village under 3,000 residents.
- An owner drives where no walk leads and a ride would take over 1.5 times as long as the drive. 1 owner in 5 drives
  even where a good line goes. No drive is planned over a peep hour, about 100 tiles (user: "i'd say 1 hour max").
- With a car a peep can hold a job no line reaches.
- Cars queue, block and wait at lights as any road vehicle. A town full of cars keeps the next ones at the kerb.
- Cars touch no company's money, fuel, rating or vehicle count, and nobody ever buys or sells one.
- No company can pick a car's paint. Silver cars turn ice blue while a company is grey or white.
- A click on a car opens its driver's window.
- Code: `docs/peeps-cars.md`.

## Company jobs

- Every company site employs staff who must get there, and short staff costs something.
- Depot: 2 mechanics plus 1 per 5 vehicles based there. A short depot services the share of visits its shift covers. A
  skipped vehicle stays overdue and wears twice as fast.
- Station, airport and dock: staff only while a vehicle's orders stop there. Posts are 1 per rail platform track, 1 per
  road stop tile past the first, 2 per dock, a 2 controller tower and 6 firefighters per airport, 4 ground crew per
  stand and 2 per heliport. Heads on top are 1 per 200 passengers a day at ground stations, 1 per 5 at airports, 1 per
  230 t a day of freight and 1 per tonne at airports. A lone road stop has none.
- A short station loads at 50% plus 50% of its shift's filled share. An airport's hangar mechanics (2 plus 1 per 5
  aircraft) set its loading speed too.
- HQ: 10 office staff plus 1 per 10 vehicles, on weekday hours. Short changes nothing. An HQ with no staff makes no mail.
- A site is open its serving lines' windows, all day with a vehicle that has no line. The day splits into the fewest
  equal shifts of at most 9.5 hours (all day is 06, 14 and 22). Night staff are a third of day staff, rounded up, when a
  vehicle runs at 02:00. Rest days pool as 7/5.
- Hiring is at once. Staff leave after a smaller count has held 3 peep days. Only staff on site count toward the share
  (user, 2026-11-17).
- Shown as `Mechanics: 3 of 6   3 local  0 ride in` in the depot window, and like lines in station and company windows.
- Code: `docs/peeps-company-jobs.md`.

## Open

- (default) Grocery split and shared art for the multi-temperature reefer and milk tank:
  [figures](../design/vehicle-set-figures-and-money.md).
- Rail unit prices judged in play, and diesel against electric trains: [train roster](../design/train-roster-and-track.md).
- A council wish paying part of an electric bus, and noise: [electric bus](../design/electric-bus.md).
- (default) A summer stay books only while a standby is free: [drivers](../design/drivers-and-vans.md).

## Decisions
- [Roster and scouting](../design/vehicle-set-roster-and-scouting.md): picks, sources, licences.
- [Loads, prices and running costs](../design/vehicle-set-figures-and-money.md): before repricing or moving a level.
- [Road and tram builds](../design/vehicle-set-road-and-tram-builds.md): road slices, motorway speeds.
- [Train, ship and aircraft builds](../design/vehicle-set-train-ship-aircraft-builds.md): the other modes.
- [Train roster and track types](../design/train-roster-and-track.md): before adding, dropping or repricing a train or a
  rail type.
- [Electric bus](../design/electric-bus.md): real figures, service interval, off-sale year. Read before changing the
  bus, a battery vehicle's service or `peeps_off_sale`.
- [Curves and slopes](../design/curves-and-slopes.md): what a turn or hill costs.
- [Routes by driving time](../design/routes-by-driving-time.md): before changing what a road, light or turn costs a route.
- [Wear and fuel](../design/town-needs-vehicle-wear-and-fuel.md): the wear rule, the fuel start.
- [Fuel tanks](../design/company-fuel-tanks.md): before changing how a tank fills or empties.
- [Fuel grid and price](../design/company-fuel-grid-and-price.md): before changing power charging or fuel price.
- [Drivers and vans](../design/drivers-and-vans.md): the rounds and what was agreed.
- [Private cars](../design/private-cars.md): why and the cases.
- [Car parks](../design/car-parks.md): the next step of private cars, with [kerb cars](../design/kerb-cars.md) and
  [tall blocks](../design/tall-blocks.md).
  [Blueprint](../design/car-parks-blueprint.md).
- [Drivers build order](../design/drivers-build-order.md): steps as built, defaults, measurements. Read before changing
  how drivers or vans work.
- [Drivers round 2 fixes](../design/drivers-round-2-fixes.md): holiday cover, junction turns, van planner.
- [Van windows](../design/drivers-van-windows.md): before changing a van's window, a waiting vehicle's status line or
  the depot marks.
- [Overnight handover](../design/driver-overnight-handover.md): a vehicle waiting the night sends its driver home.
- [Company jobs](../design/company-jobs.md): depot, station, airport, dock and HQ staff.
- [Transport staff](../design/company-jobs-transport-staff.md): read before changing station staff counts or shifts.

Other systems: [industries](industries.md), [town-needs](town-needs.md), [council](council.md).
