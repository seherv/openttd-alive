# Town needs: vehicle wear, fuel supply and power staffing

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Vehicle wear (agreed with the user 2026-10-15), in place of breakdowns and repairs, which go for good with their settings. The more a vehicle is out working, the more it wears and the more it costs to run. It must not ruin vehicles every year, but become a factor at some point in a long game.
  - One wear number per vehicle that never resets, growing with time out working (running time, not stopped or in a
    depot). While its service is overdue it wears twice as fast. A depot visit stops the extra wear but undoes
    nothing, so depot visits come back: vehicles service at their interval again, where today the base game skips
    servicing with breakdowns off.
  - Wear raises the running cost, slow at first and faster later, up to double the new cost and no further, so an
    old vehicle still nets about half a new one's. The pace follows each model's life: running cost doubles at half
    its life, so the MPS Regal Bus (12-year life) serviced on time reads +3% after 1 year of work, +11% after 2,
    +25% after 3, +44% after 4 and +100% after 6, about 35 hours of play at day length 28. The Kirby Paul Tank (15)
    doubles after 7.5 years, the MPS Oil Tanker (30) after 15. A bus never serviced reaches double after 3 years,
    since it wears twice as fast (corrected from about 4, user, 2026-10-18).
  - The player sees it in the vehicle window's running cost line, "Running Cost: £10,100/yr (+44% wear)", and in the vehicle list, a wear figure on each row and a sort by wear (REDESIGN.md Vehicle windows). No news.
  - Autorenew follows wear: the company's autorenew setting renews a vehicle once its wear reaches a share the company sets, default +100%, in place of the age setting. A renewed vehicle starts at no wear.
  - Defaults unless the user objects: a vehicle's value and the base game's "getting old" news stay tied to age, and a vehicle bought second hand or kept through a company merger keeps its wear.
- Vehicle wear built (2026-10-16, jgrpp 51e31f6). Each part of a vehicle counts the days it ran, twice while its
  service is overdue, from the day its interval passes until it reaches a depot. Its running cost is the cost new
  times 1 plus the square of its days worked over half the model's life, at most double. A rear engine head and a
  wagon wear by their model's life, and a train's wear in the windows weighs each part by its running cost new.
  Autorenew renews an engine at its next depot visit once its wear reaches the company's share, and the new one
  starts with none.
  - Readings, unless the user objects:
    - A day of wear is a day of running at any day length, so at day length 28 a Regal Bus serviced on time reads +44% after about 35 hours of play, as decided. Loading at a station counts as running, as it does for running costs. A stopped vehicle and one in a depot wear none, overdue or not.
    - Breakdowns, repairs and reliability leave every window: the purchase list's reliability line and sort, the
      details window's reliability line, the train details' reliability and breakdown figures, the order conditions
      on reliability, and the settings. Service intervals in percent go too, since they counted reliability, and a
      save that used them gets the type's default days.
    - The removed settings stay in the code as fixed values that keep the breakdown code from running. A script
      reads breakdowns as off and the others at their old defaults, and setting any of them to another value, or
      autorenew months, fails. A vehicle's reliability still counts down and resets at a service for the scripts
      that read it, and nothing in the game reads it. A road vehicle that hits a train at a level crossing and
      overheated brakes no longer break a train down. With disasters on, a UFO still breaks down the vehicles near
      where it comes down.
    - A company whose service interval for a type is Disabled never services those vehicles, whatever their own
      interval, so they always wear twice as fast, and the settings' help says so. With autorenew on, the getting
      old news stays off, as in the base game, so an old vehicle not yet worn gets neither the news nor a renewal.
    - Renew at wear runs from +10% to +100% in steps of 10. A vehicle with servicing off never visits a depot, so it never renews, as with the age setting. Template replacement's "Old Only" reads "Worn Only".
    - The base game sells no used vehicles, so a merger is the only way a vehicle changes hands, and it keeps its wear. A save from before the build loads with no wear and its breakdown state cleared.
  - Tested at day length 28 unless told otherwise:
    - On the money test's new map with the default 150-day intervals, an MPS Mail Truck (15-year life) read +2%
      after a year of work, +7% after 2, +16% after 3, +29% after 4, +46% after 5, +66% after 6 and double at 7.6
      years, each within a tenth of a percent of the curve, then autorenewed to a new truck with no wear. The Kirby
      Paul Tank spent about a tenth of its time overdue on its way to the depot, so it wore 401 days in 364, doubled
      at 6.9 years of age and renewed. With servicing off the trucks wore twice as fast from the first month and
      doubled at 3.8 years.
    - Renewing at +50%, a truck set to +55% renewed at its next service, and the others renewed once past +50%, in their fifth and sixth years.
    - A truck stopped on the road, one stopped in its depot and a stopped train gained no wear in 12 months, overdue or not. A truck made overdue wore twice as fast until it reached its depot.
    - On the standard save, a RoadRunner Regal Bus set to 4 years of work kept its wear, and kept wearing, when
      RoadRunner merged into ChooChoo. Played 78 months, no vehicle broke down, and RoadRunner's Regal Buses read
      +12% after 762 days of work, the curve's figure. Saved and loaded at the end, every vehicle came back with its
      wear to the day. The standard save, from before the build, loaded with no wear and nothing broken down, and so
      did a save the build before had played for 2 months with breakdowns on normal, its companies renewing at +100%
      with their renew money kept, RoadRunner's £60,000. A ChooChoo train set to 2,000 days of work read +30% on its
      engine and on each of its five wagons.
    - A sync test at day length 1 kept the server and client the same for 6 months while vehicles wore, MogulAI's road vehicles stopped servicing, a RoadRunner Regal Bus set to +100% renewed at its depot into a new one with no wear, and a ChooChoo train set to 2,000 days of work wore on.
    - In the GUI a RoadRunner Regal Bus read "Running Cost: £7,560/year (+44% wear)" with no reliability line, and
      RoadRunner's list sorted by Wear read "Profit this year: £71,946 (last year: £501), wear +44%" first. A
      ChooChoo train's information tab read "Wear: +36%" under its UU '37' (Diesel). The settings window found no
      setting for "breakdown", and its autorenew lines read "Autorenew worn vehicles: On" and "Renew at wear:
      +100%".
    - Against the build before, over 24 months the standard save's AIs fared alike: MogulAI sold its trucks in the
      first months with both builds and RoadRunner kept about 50 to 60 road vehicles. ChooChoo lost £4.8 million in
      place of £6.4 million, since its repairs had cost more than wear has cost it so far.
    - tools/moneytest/check.py passes. The standing regression run passed after the review's fixes: 16 months of
      sync test, in which ChooChoo, with no repairs to pay, lived on and sold 11 of its 23 trains, and trAIns went
      bankrupt and a new company took its place, 6 months of play, and the bench at 3.62 s against 3.01 s for stock
      JGR.
  - Known:
    - Twice as fast while overdue makes a bus never serviced double after 3 years of work, not about 4 as the decision said. Decided (user, 2026-10-18): twice as fast stays, and the figure is 3 years.
    - Under wallclock timekeeping wear counts economy days while a model's life counts calendar days, so wear stops following life there. Our games keep calendar time.
    - MogulAI and trAIns weigh an engine's reliability only with breakdowns on, so they now leave it out. RoadRunner still weighs it, though it means nothing now.

Decided (2026-10-06): power stations stay, to power the company's electric trains as fuel supplies depots. No vehicles cargo.
Decided: every new effect must be visible in game (vehicle status lines, depot and grid panels), so a player can tell why things happen. No start-of-game note (user, 2026-11-19), since only the user and one friend play.
Decided: gas stations do not imply private cars. The user wants depots to need fuel supplied. Directions pending: (A)
market fuel always buyable at a premium, delivered fuel cheap; (B) local fuel stock with soft shortage, vehicles run
slower and break down more when dry, never stop; (C) no fuel, no departure. User wants between soft and hard, no magic.
Decided: the staffing fill order for fuel and power. Fuel: local depot or town gas station stock, then fuel borrowed
from other depots on the route, then emergency delivery from an outside supplier at a premium after a delay (a depot
switch), then rationing that thins departures. Tankers can refuel from their own load, which breaks the fuel-delivery
deadlock. Power: own power stations, then other grids the company owns, then import from the outside grid at a premium,
then load shedding that holds electric trains at stations by line priority. Earlier recommendation B: road vehicles
refuel at town gas stations (one delivery serves residents and buses), depots in a town draw on its stock, remote depots
need direct delivery. Electric trains draw on a power grid: power stations make power from delivered coal, electrified
track near a supplied power station joins the grid, a shortfall cuts electric trains' power. Phase it, each part behind
a setting: road fuel, then the grid, then diesel and steam at depots, then aircraft. Reopened (user, 2026-10-09): petrol
stations sell to residents, and company fuel becomes a running cost saver instead of a requirement, such as free fuel
for road vehicles from a depot the company supplies from its own oil chain, and market fuel otherwise. Decided (user,
2026-10-09): company fuel is a running cost saver only, never a requirement, since every place sells fuel, a village
shop's pump under 1,000 residents and a petrol station per 3,000 from there. The fill order above goes. Open in TODO.md:
its form and prices, with session openttd-alive-5d.
Accepted ideas (user liked all): kids and students with school runs and city universities, night shifts at hospitals and
factories (built at hotels and big offices, see Night shifts), housing pressure growing sleeper towns, retirees taking
leisure trips, festivals as seasonal attraction spikes, mail as letters to family, empty-shelf news.

Facts: base game has no school, hospital, gas station or grocery house, and temperate has no food cargo. Standard cargo
labels cover FOOD, MILK, MEAT, FISH, TATO, FRUT, PETR, TOUR, BDMT across FIRS, OTIS, XIS, ECS and others. No standard
label exists for eggs or medical supplies. Peep week is ~49 real minutes, a DLF 24 summer is ~10 peep days.

## Checkpoint: company fuel

company fuel (user, 2026-10-09, DESIGN.md the gas station line in Town needs and daily life). Decided: a running cost
saver only, never a requirement, since every place sells fuel. Open, with session openttd-alive-5d since money shapes
it: the form. My view: a fuel tank at the depot filled by delivering fuel to it, kept apart from the towns' petrol
stations so no delivery is paid twice, filling up at each service rather than from a home depot, and fuel charged by
distance driven as its own part of running costs.
Decided (user, 2026-10-29): that form. A fuel tank at each depot filled by deliveries from the company's own oil chain,
vehicles fill at each service visit, fuel its own running cost line by distance driven, a full tank cuts it to zero for
the vehicles that service there. Built after the prototype.
Extras (user, 2026-10-29: all): electric vehicles charge free at a depot on a grid the company's coal feeds, so one
tank serves diesel and electric; fuel burn per model in the vehicle set generators, newer models burn less; the market
fuel price follows how much oil reaches the map's refineries, felt by every company; the depot window shows a tank
gauge, the vehicle window splits running cost into wear and fuel, finances get a fuel row. Dropped: a tanker order
that fills a depot directly, a station beside the depot does the job.
Planes (user, 2026-11-16): a fuel farm tile at a modular airport is their tank, filled by fuel delivered to the
airport's station, planes fill at their hangar service (docs/ui/airport-tool.md).
Built 2026-11-17, step 1 ([../peeps-fuel.md](../peeps-fuel.md)): each model's burn from its set, sourced from 2020
on, charged by distance at fixed 2020 prices that rise with inflation (diesel and petrol €1.10/L, jet €0.60/L,
marine gas oil €0.40/L, power €0.12/kWh), a Fuel row in finances, and this year's fuel in the vehicle details. The sets
lower running cost by a typical year's fuel. Depot tanks, free grid charging and the market price come next.
Step 2 agreed 2026-11-17 (user): depot tanks and fuel farms, in [company-fuel-tanks.md](company-fuel-tanks.md).
Step 3 agreed 2026-11-19 (user): power credit and market price, in
[company-fuel-grid-and-price.md](company-fuel-grid-and-price.md).
