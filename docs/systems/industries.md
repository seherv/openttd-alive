# Industries: current rules

What industries make and need, who works in them, when they take deliveries, which stops reach them, how freight lines
serve them, how big they are, and the farm and sea cases. The decision pages at the end give the reasons and lose to
this page where they disagree.

Amounts are real amounts a peep day (one day/night cycle, about 19.5 real minutes). Stores and power
([town-needs.md](town-needs.md)), houses ([town-life.md](town-life.md)), vans, boats and drivers
([vehicles.md](vehicles.md)) and map generation ([world-generation.md](world-generation.md)) have their own pages.

## Crews and output
- Jobs follow real plants (coal or iron ore mine 120, steel mill 300, clothing factory 120, refinery 100, bakery 25,
  dairy 20, power station 60, arable farm 5, dairy farm 6). A producer's jobs follow its rate, a sized factory's its
  size share. Jobs never grow a town, and an industry never takes company staff (user, 2026-11-16).
- Turnout is shifts worked over the day's jobs. Contractors cover a quarter of the shifts nobody worked, so output is
  25% plus 75% of turnout, a straight line (user, 2026-11-16).
- Contractors come after 2 short peep days, stay at least 10, and leave a quarter of their surplus a day once workers
  take over. On a day the staff rest (a school outside school days) none are called.
- A new arrival counts at once and a smaller crew only from midnight. The Workers row reads "5 open, too few workers in
  reach, 46 people didn't come to work today, 3 hired, not started yet", or "46 people missed their ride" when that is
  the whole reason ([../design/shift-rides.md](../design/shift-rides.md)).
- A producer's table amount a peep day is coal and iron ore 500 t, sand 300 t, forest 100 t, oil 20 t, arable farm 5 t,
  dairy farm 5,000 L, mixed farm 2 t, greenhouse 5 t, fish 3 t, times its size share and its crew's output.
- Code: `docs/peeps-industry.md` Workplaces and crews

## Hiring
- A new passenger link hires at once from the homes in its reach groups. A new industry hires from the homes within
  walking range and the nearest stops' zones, up to 4,096. Job seekers come first, then day workers with a house, store
  or company job, nearest homes first. Company staff never move.
- A hired peep at home before 13:00 on a workday rides in and works a full shift. Others start next morning. A peep that
  cannot reach the job skips the day and quits after 5.
- A day worker with a house or store job has a 1 in 10 chance a day to move to an open industry job in reach.
- A stop by an industry takes passengers because the industry has jobs, not workers. A running vehicle's orders announce
  a stop, so a new bus line fills a mine the same day with no wake-up visit.
- Code: `docs/peeps-industry.md` Workplaces and crews

## Shifts
- Round the clock (shifts 06:00, 14:00, 22:00) are the steel mill, refinery, power station, glass works, plastics plant,
  textile mill, bakery, coal and iron ore mines and oil wells. Two shifts (06:00 to 22:00) are the dairy, abattoir,
  household goods factory and pharma lab. All else works by day.
- A shift plant rosters its crew like a station. A day holds 5/7 of the jobs in duties, so each worker rests 2 days in
  7.
  A crew too small for a duty on each shift runs by day.
- Each shift needs a stop service before it starts and a ride home at its end, the 22:00 one too (user, 2026-12-03).
  Without one the worker skips the duty, and 5 duties in a row skipped or over an hour late make it quit, drivers
  aside (user, 2026-12-17). The skip reads "no ride by shift start" or "no ride home after shift" while a route
  exists, "no route" only when none does.
- A worker takes the latest runs that arrive 10 minutes before the start, less the walk in, changes included. A
  vehicle of no line counts by an estimate, twice the ride plus 45 minutes, and must call at the stop at that hour. For
  drivers every ride is estimated ([shift-rides.md](../design/shift-rides.md)).
- A plant with night jobs is lit after dark. The Workers row shows each shift's filled share.
- Code: `docs/peeps-industry.md` Shift plants

## Linked production
- Each product has a linked rate, units a peep day, worked out for the whole map once a peep hour. A network's need is
  the sum of its takers' needs, and a taker in several networks splits it. A supplier gets need over supply times what it
  can make, never more. Houses at a stop take all on offer.
- A taker counts once with every supplier that reaches it, fuel tanks and power credits included. Takers that make
  nothing take their need first, and plants share what is left.
- Each hour an industry makes the smaller of its crew's hour and its rate's hour. A plant works its stock at the pace of
  its best product, so one nobody buys never stops the other (a refinery's fuel and chemicals).
- Slop is a by-product: it comes out as bread and dairy are made, a quarter of a tonne per tonne worked. Its buyers
  never set a plant's orders or pace, and it is never held back. With no stop taking it, what is past 2 days is lost.
  Bugo farms and fish farms eat slop or grain.
- A product with no stop, no buyer or no need is held back. It neither grows nor shrinks at the monthly change, and its
  industry counts as working, so a plant never closes for standing idle (default).
- The window shows "1,200 of 2,800 litres of milk a day", "no buyer in reach" or "buyers need none".
- Code: `docs/peeps-industry.md` Linked production

## The producer store and the flow
- An industry makes and sends output once a peep hour, all of it. The rating only splits it between stops and companies.
- Output no stop takes waits in the producer store, up to 2 peep days of what the crew can make. Then the industry
  stands
  idle. The store pours to the first stop that collects, within the hour.
- Transported counts cargo when a vehicle first takes it. The production line ends with the ready figure, and a full
  load
  reads "Loading milk, full in about 10 h, Prados makes 290 litres an hour".
- Code: `docs/peeps-industry.md` Hourly flow, whole output and transported

## A factory's need
- A sized factory has a limit, the tonnes of all inputs it works a peep day (dairy 5, abattoir 5, bakery 6, bug farm 4,
  glass 5, textile 6, clothing 6, pharma 4, refinery 22, steel mill 12, plastics 4, furniture 3, household goods 6 at
  the middle size) times its size share. The window reads "Processes up to N t a day".
- Each peep hour the buyers' need splits over the suppliers that can serve them, first by what each can make, then by
  its spare room, never past its capacity. That is what each product is asked, and its rate splits the same way.
- An input's flow is its share of what its products are asked. The main input covers what the other inputs' deliveries
  leave, so no input of an asked plant has flow 0. Its need is flow plus the refill toward its stock target over its
  stock days, held to the limit.
- A platform's drilling fuel follows what its oil is asked, 1 t a day at full. A fish farm eats 1.2 t of feed a tonne
  of fish and makes half its fish with no feed in stock.
- The input line ends with who the need is for, or says the buyers are supplied.
- Code: `docs/peeps-industry.md` Asked, need and the shared stop

## Room and stock lengths
- Each cargo keeps its stock days (user, 2026-12-10): fresh 3 (milk, eggs, vegetables, fish, dairy, meat, bugos, bread,
  livestock), made goods 7 (goods, clothing, furniture, medicine, glass, steel, plastics, textiles), bulk 14 (all else).
  A platform keeps 14 days of everything.
- A factory's or power station's room is its stock target, at least 52 t (two loads) while anyone needs some, else
  none. An input that spoils in stock (refrigerated cargo, livestock) gets no 52 t floor (user, 2026-12-11), so a big
  load waits aboard instead of spoiling. Store shelves, yards, kitchens and fuel tanks keep their cargo's days of use,
  a tank at most its size.
- An intake closes at its room and reopens at half, checked after each hourly rate pass, so a plant a buyer just
  reached opens within the peep hour. A closed intake's stops stop accepting at once, and the news names a main input
  the plant waits for.
- Code: `docs/peeps-industry.md` Asked, need and the shared stop, `docs/design/demand-rule-blueprint.md`

## Receiving hours
- Round the clock plants take deliveries at any hour, two shifts 06:00 to 22:00, day plants, stores and vanilla types
  06:00 to 18:00. Platforms and night-staffed stores (city hospital, police, fire) take them at any hour (user,
2026-12-03).
- A truck at a shut door waits and unloads at opening, the first to arrive holding the door's room. The wait costs no
  running cost and no wear (user, 2026-12-17). Trains (user,
  2026-11-17), ships and planes (user, 2026-12-03) drop in the yard at any hour and never wait. That freight counts in
  stock at once (default).
- A departure whose door would be shut on arrival stays in. A shut door never changes acceptance or need.
- The player sees "Waiting, dairy opens 06:00" and, in the industry window, "Takes deliveries by road 06:00 to 18:00, at
  any hour by rail, sea or air".
- Code: `docs/receiving-hours.md`

## Freight reach of a stop
- A freight stop reaches industry tiles within 1 tile. Mail and houses keep the full square.
- A stop is built for one industry, the one nearest the build. For a cargo two reached industries trade it serves only
  that one. It serves any other industry it touches, as a bay on a shopping street serves each store.
- Nothing the game builds goes within 1 tile of an industry but a store, so a plant keeps a yard. Roads and rails may
  cross it. Sand pits, the refinery and oil wells are founded with a side on water, and greenhouses on open land at a
  town's edge (user, 2026-12-01).
- A short run to the shop down the street is one call of a round, never a trip of its own.
- Code: `docs/design/freight-stop-reach-blueprint.md` Parts

## Delivery at a shared stop
- A store takes up to its cargo's stock days of its own use first. The rest splits among the takers with room by need, none past its
  room, then evenly. Fuel tanks and power credits join that split up to their target, then top up to full last. JGR's
  delivery mode setting is no longer read.
- Per station, cargo and industry there is an on or off switch, set by the station owner only. An off taker gets nothing
  there, and with every taker off the freight stays aboard. A later taker starts on. No larger-share mark (user,
2026-11-16).
- The station window lists each shared cargo, "Soybeans go to [x] Central lechera 3.2 t a day". A taker whose product
  nobody hauls fills up and stops asking.
- Code: `docs/peeps-industry.md` Asked, need and the shared stop

## Freight on call
- A line with no passenger or mail main cargo runs a booked departure only when there is cargo to carry, room for it at
  a stop, and the load is worth it. Worth means it fills the vehicle, or a taker holds under 2 peep days of its need, or
  no vehicle has run for a full peep day.
- With no call the departure is stayed in. The vehicle waits in the depot, freight aboard or not, its status says why,
  and the line window shows "stayed in" with yesterday's load.
- A freight vehicle without a line does the same (user, 2026-12-16): at the end of a round it waits in the depot until
  its freight calls. Its load counts over the whole vehicle, all cargoes together, and it goes at 80% of what fills it
  or its buyers. A shop or company fuel tank under a peep day of its use sends it at a quarter (user, 2026-12-17).
  A factory never does, since it uses up all it gets.
- One book holds what is on its way to each buyer, every company's. A vehicle goes out only for freight nobody else
  fetches and loads no more than its buyers have room for (user, 2026-12-16).
- On a line a full load order holds a vehicle only where its cargo goes on by transfer. Without a line it replaces the
  80%: the vehicle waits in the depot until the cargoes loaded there are full, all or any one (user, 2026-12-17).
- A freight vehicle whose stops have nobody buying its freight stays in and says so, on a line or off one (default). One
  that brings freight to a stop where another vehicle takes it on has a buyer.
- Code: `docs/freight-book-code.md`, `docs/lines-on-call.md`, `docs/line-supply.md`

## Sizes and giants
- A sized type (arable, mixed and dairy farms, coal and iron ore mines, oil wells, steel mill, refinery, plastics plant,
  dairy, abattoir, household goods and furniture factories) has three layouts. The layout is the size and holds the
share
  of the table figure. A maker has 60%, 150%, 400%, a farm 12.5%, 50%, 167%, a factory 50%, 100% and 330% (steel mill)
  to 600% (dairy, abattoir). Other types start at half to 1.5 times by layout tile count.
- A funding player picks the size, giants too, and price is the only limit (user, 2026-12-16). The price is the type's
  times the share. Councils, scripts and prospecting found the small one, or a farm's second.
- Map generation founds 1 giant of each sized type for every 524,288 map tiles (2 on a 1024 map), a third of the map
  apart, holding at most two thirds of the wanted output. A type wanted under 10 times gets none. Giants need many small
  suppliers.
- A maker or farm grows by a twentieth in a month it sold over 80% of its output, a factory in a month it worked over
  80%
  of its limit. A maker or factory past its site takes the next layout over its own tiles when free level land is
  round it, and never shrinks.
- A town farm is a farm on the tiny site. It never closes and grows to the small farm at most.
- Code: `docs/industry-sizes.md`

## Farms and fields
- A farm shows its size by its fields, about 15 tiny, 60 small, 200 big, one block joined to its buildings.
- Fields block building like the farm's buildings. Rail, road and bridge tools refuse them, tunnels pass under. Only the
  bulldozer and buy land clear fields, and the buildings stay reachable (user, 2026-12-02).
- A clear costs the industry price per field lost, one loss a drag. The farm loses the cleared tiles and every field
  they
  cut off, its output drops by the lost share, and it closes with its last field.
- A drag tints cut-off fields red and the tooltip reads "Bakker farm loses 23 fields, 17 cut off, EUR 46,000, output
  -18%".
- A town takes a field only on the block's outer rim and only from an unserved farm.
- Code: `docs/industry-sizes.md`

## Sea industries
- Fishing grounds and the sand bank take no passengers. A ship's crew loading their catch is their workforce, 3 at a
  fishing ground and 4 at a sand bank. With no boat contractors work it at a quarter.
- The offshore platform has 24 jobs on a 28-day rota, 14 days aboard. Supply ships bring food (14 days of room) and fuel
  (1 t a day). Fuel raises its output, none lowers it to half, and with no food the crew goes home.
- A fish farm has 6 jobs hired at its shore base, taken out by its own workboat at 06:45.
- Crew boats are driven by the game and belong to no fleet. Wind farms are dropped (user, 2026-11-19).
- Code: `docs/peeps-industry.md` Crews that work from boats, `docs/peeps-vans.md` for the boats

## Open
- Held back keeps its industry open, yard stock counts at once and "Nothing to carry" are defaults, see the decision
  pages.
- Types whose layouts match in size (sand pit, fish farm) keep a random start rate, see industry-size-at-a-glance.md.

## Decisions
- [Industry orders](../design/industry-orders.md): needs, the taker switch and the split.
- [Linked production](../design/linked-production.md): producers make what buyers need. Read before changing what an
  industry makes or asks for.
- [Demand rule diagram](../design/demand-rule.html): the agreed one demand rule.
- [Demand rule blueprint](../design/demand-rule-blueprint.md): parts, joins and cases of the one demand rule. Read
  before building or fixing it.
- [Where a need goes](../design/where-a-need-goes-blueprint.md): takers listed once, power wants split by coal supply,
  tanks and credits at a shared stop. Read before changing the survey, the power pass or the stop order.
- [Freight departures on call](../design/freight-departures-on-call.md): a departure with nothing to carry stays in.
  Read before changing a freight line's claims.
- [Freight waits off a line](../design/freight-waits-off-a-line.md): the book of freight on its way, the load cap, the
  depot wait without a line. Read before changing who goes out for what.
- [Receiving hours](../design/receiving-hours.md): when industries take deliveries, and the yard drop. Read before
  changing when an industry accepts cargo.
- [Producer store](../design/producer-store.md): output kept before a stop collects it.
- [Freight flow pace](../design/freight-flow-pace.md): hourly output and whole output to the stop.
- [Service start lag](../design/service-start-lag.md): stops served from orders, same-day riders.
- [Jobs found online](../design/jobs-online.md): hire the moment a line reaches an industry.
- [Job scale](../design/job-scale.md): how many people a workplace employs.
- [Industry shifts](../design/industry-shifts.md): round the clock and two shift plants.
- [Passenger trips that follow the lines](../design/passenger-demand-rule.md): shift rides timed by the line timetable.
- [Industry workers, step A stage 6](../design/industry-workers-step-a-stage-6.md): crews, contractors, stock, spoilage.
- [Industry giants](../design/industry-giants.md): huge industries with small ones around them. Read before changing how
  many industries a map gets or how big they are.
- [Industry giants blueprint](../design/industry-giants-blueprint.md): parts, joins and cases of giants. Read before
  building or fixing giants.
- [Industry size at a glance](../design/industry-size-at-a-glance.md): the layout sets the starting rate. Read before
  changing layouts or starting rates.
- [Farm fields](../design/farm-fields.md): size shown by fields, what blocks building. Read before changing fields or
  farm output.
- [Farm loss preview](../design/farm-loss-preview.md): the tint and tooltip of a field-clearing drag. Read before
  changing a drag that clears fields.
- [Sea industries](../design/sea-industries.md): how fishing, platforms and fish farms are staffed. Read before changing
  an industry on water or its jobs.
- [Sea staff boats](../design/sea-staff-boats.md): how crews reach a sea workplace. Read before changing how crews reach
  a fish farm, platform or wind farm.
- [Shared stop delivery](../design/shared-stop-delivery.md): which industry a stop delivers to. Read before changing
  which industry a station delivers to.
- [Freight stop reach](../design/freight-stop-reach.md): 1 tile reach, built for one industry, the ring. Read before
  changing which industries a stop reaches.
- [Freight stop reach blueprint](../design/freight-stop-reach-blueprint.md): which part owns each rule. Read before
  building or fixing reach.
- [Freight stop reach cases](../design/freight-stop-reach-cases.md): the test rows. Read before writing or running a
  reach test, or when code cites a row id.
- [Slop](../design/slop.md): leftovers of bakeries and dairies that feed bugo farms, and the by-product rule. Read
  before giving an industry a second product.
- [Industry set scouting](../design/industry-set-scouting.md): what released industry sets cover.
