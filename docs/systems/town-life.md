# Town life: current rules

Peeps and their homes, the peep day and its trips, kids, students, retirees, weekends, festivals, civic buildings,
town mood, company ratings, moving house, town character, sprawl and the day and night look. The decision pages at the
end give the reasons and lose to this page where they disagree.

## Peeps and homes
- One peep per resident. A house splits into residents and jobs by its look. Peeps move in when a home completes and
  leave the map when it is removed. Town population counts residents only.
- At move-in a peep is a kid 17%, retired 20%, else an adult. Of all residents 50% seek work and 4% are students. Only
  adults seek work or are night owls (10%, shown only while jobless). Habit is regular 70%, outgoing 20%, partygoer 10%.
  Travel appetite is homebody 30%, normal 55%, adventurer 15%.
- A peep gets a family town, never its home town, weighed by residents times (reach² / (reach² + d²))². Reach is 32
  tiles times the square root of the home town's thousands of residents (at least 16). Only towns within 10 reaches
  count.
- A jobless adult looks once a peep day, first for an opening within a 10 tile walk, else the nearest of 8 random
  workplaces near its own stop that the link graph joins to a stop near home. It keeps a job until the workplace closes
  or it skips 5 commutes in a row for want of a ride. On set shifts, one over an hour late counts as skipped.
- Code: `docs/peeps-towns.md` Houses.

## Peep day and clock
- One clock, the peep clock, for everything including timetables and boards (user, 2026-10-29). A peep minute is 30
  ticks, a day 43,200 ticks (about 19.5 real minutes). A walker takes 74 ticks a tile and walks at most 10 tiles.
- A new game starts on a Monday at 7:00, day length 76. The week runs Monday to Sunday and the status bar shows the
  weekday.
- Code: `docs/peeps-code.md` Units. Vehicle pace is on [vehicles.md](vehicles.md).

## Commute and trips
- A worker sets off 6:00 to 9:00, most (75%) in a rush from 7:00. A job within 10 tiles is walked, else the peep needs a
  planned ride there and back or skips the day. A shift is 8 hours, then it comes home the same way.
- A skipped trip costs 4 happiness, a failed one 8, a stranded day 16, a crash 32, a missed wish 1. A stranded peep
  looks for a ride home once a day and walks home after 3 days.
- Peeps are the town's passengers, houses make none. A boarding adds one passenger tagged with the trip key (boarding
  and alighting station), which never changes. A sweep lifts waiting peeps every 256 ticks. Removed cargo lets its peeps
  off where it happens and they head home. Town figures count a trip that wanted a ride as made.
- Every bundle of cargo follows its own route, chosen when it starts (source routing). After an order edit it stays
  aboard while its own vehicle still goes there. Else a packet whose route breaks replans where it is, to another route
  to its destination, else home, else it waits. A node's supply counts sixteenths of a unit so small suppliers keep
  routes.
- Freight left at a stop with no route goes along with the next vehicle with room that is sure to call at its
  destination.
- Passenger demand comes only from the peeps' own commutes, outings and visits, counted at the stop nearest home.
- Code: `docs/peeps-code.md` Peep trips on cargo packets, Cargo destinations. `docs/peeps-towns.md` Commute pass.

## Leisure, family and tourism (also the code page for night shifts, kids, weekends and festivals)
- A trip takes a workday off on 3.6% of workdays (5% for a jobless peep). Homebodies go half as often and as far,
  adventurers twice as often and three times as far.
- 5% of outings (10% on a Sunday) visit family instead. A family town with no route counts as unmet. One too far for a
  day becomes a trip with a stay.
- A worker goes out in the evening (18:00 to 20:30) on 1 day in 5 (regular), 2 (outgoing) or 3 (partygoer). A jobless or
  off peep goes out on half of days. Night owls go midnight to 7:00. A visit lasts 1 to 3 hours. A skipped outing costs
  no happiness but counts as unmet demand.
- The planner scores a place by mass times reach² / (reach² + t²), t half the ride there and back, reach 660 ticks times
  the square root of the town's thousands of residents (at least 330). It keeps the 16 strongest places per origin
  within 9,240 ticks there and back. A peep draws only a place it can reach and leave with time for the longest visit
  before midnight.
- A town pulls by its sights, each with a strength and a reach in ticks (tables in `docs/peeps-towns.md`). City reach is
  1,320 times the square root of thousands (at least 330), coast and mountain peak in season, and arrivals raise a
  town's interest.
- A trip stays over when a ride there and back with a 3 to 6 hour visit does not fit before midnight. A stay is 1 to 3
  nights. Beds are 1 per 25 residents plus hotel beds. A full town turns the trip away as a missed wish and counts it
  for hotel demand ([town-needs.md](town-needs.md)). A stay in the family town sleeps at the family's 4 times in 5 and
  takes no bed. A guest goes out each morning 8:00 to 11:00 from its bed.
- Code: `docs/peeps-towns.md` Leisure, family, night shifts and tourism.

## Night shifts
- Hotels, police, fire and city hospitals work a quarter of their jobs at night, big offices 5%.
- A night worker leaves 21:00 to 23:00 and is home 6:00 to 8:00. It goes out 13:00 to 15:30 and is home by 20:00. If the
  network fails it, the employer drives it, or picks it up after an hour. It loses no happiness and is never stranded on
  the way to or from work.

## Kids, students and retirees
- A kid walks to the nearest school at 7:30 to 7:55 and is home 15:00 to 15:20, by a ride when not in walk. A kid with
  no school in town rides to the nearest town with one if the rides fit. A kid's days off and errands stay on foot in
  its own town, clinic visits excepted (user, 2026-12-03). A missed school day costs happiness 3 days running.
- A student goes 8:00 to 9:30 to the nearest university within 154 tiles by walk or a ride within the outing limit, and
  is home 14:00 to 18:00. No university in reach means home without a miss, no way there means a miss. A university has
  100 jobs and comes at 10,000 residents, or from founding in a university town.
- A class run past the outing limit reads "ride too long". The plan and the trip both time it by the quickest way over
  the line links, routed or not, so its count holds whichever way the route goes
  ([passenger-demand-rule.md](../design/passenger-demand-rule.md)).
- A retiree takes breakfast at the bar 5 days in 7 (leaves 8:30 to 10:15) and tapas 1 day in 2 (13:00 to 14:30 or 19:30
  to 21:30). The bar is the nearest stocked cafe, restaurant or village shop in walk (user, 2026-10-31).

## Weekends and summer
- Saturday and Sunday close offices, schools and universities (office blocks, offices, shops and offices, the warehouse,
  the bank, town halls, post offices). Closing goes by the workplace, never by who works there (user, 2026-11-01).
  Crews, other stores, sights, hotels and night shifts work every day. A workplace standing for no original house counts
  as an office (default). A peep off on a weekend plans as a jobless one.
- Summer is July and August. Kids and students have no classes and school staff rest, while university staff work (user,
  2026-12-03). A worker takes one holiday of 2 to 4 nights, chance 1 in 2 (default), from the stop's tour table. It
  books its nights when it sets off. A summer past 64 peep days has no holidays. Lines keep one timetable every day.

## Festivals
- Every town holds one a year, 3 peep days, on a fixed date from its index, 3 in 4 between June and September. It pulls
  as a sight, strength 1,000 plus half its residents, reach as the city pull.
- From 19:00 to 23:00 strolls and guests gather at the centre. A day-tripper stays if its way home allows 60 minutes in
  the crowd. A year with under 12 peep days (day length below about 19) has no festivals. People news names the dates 2
  peep days ahead.

## Civic buildings and offices
- Under 1,000 residents a town gets a church, a town hall, a post office and a library. From 1,000 it adds police and
  a fire station, from 5,000 a city hall and from 10,000 a main post office, central library and police headquarters.
  Job counts and size steps are in `docs/peeps-towns.md` Stores.
- Civic buildings give jobs only, no visits of their own (user, 2026-11-14).
- Offices fill the gap to 0.45 jobs a resident in towns (100 jobs each) and 0.6 in cities from 5,000 (600 jobs each).
  Town halls and offices take the clearable site nearest the centre within 16 tiles.
- Code: `docs/peeps-towns.md` Stores.

## Town mood
- Needs are Work, Shop and Clinic. Wishes are Outings, Family, Trips, Goods and Meals. A town keeps met and total per
  kind, halving every 2 peep days.
- A leg that needs a ride counts once, when it ends, met if the peep rode there, unmet if skipped, failed or walked home
  after stranding. A skipped trip counts both legs. Walked legs count nothing.
- Each miss counts under a cause and a subject like "no route to Ashby". The Problems window lists every cause from
  one trip up, school apart from work, and the two count as one need ([problems-window.md](../ui/problems-window.md)).
- A town sheds homes under Needs met 50% and grows from 75% ([town-needs.md](town-needs.md)). People news has a hamlet
  item and a stranding item (10 stranded at one station in a peep day), one per town and kind every 30 peep days.
- Code: `docs/peeps-towns.md` Town mood and ratings, People UI and news.

## Company ratings
- A company's rating with a town moves 40 points a month toward its aim. With an active station (load or unload in 20
  days) the aim is 500 plus a rides half and a food half, each up to 250. With idle stations only, Mediocre.
- Rides half is 150 times the company's share of needed rides plus 100 times its share of wished ones, by the company
  whose vehicle last carried the peep. A wait inside the town's patience counts in full, then falls to half at 4 times
  it. Food half is 250 times its share of shopping trips that found food it delivered, kept per shelf. Poor coverage
  never costs rating, stranding does.
- A stranded peep-day costs the stranding company 1000 / residents rating points (residents at least 200) and the fare
  of a 20 tile ride. The debt halves every 2 peep days and lowers the aim. A company that brings a stranded peep home
  earns half one day's cost.
- A station counts 1 tile farther per 50 points its owner's rating sits below 500 (grudge) and 1 tile closer per 100
  above it, at most 5 (liking). Rides, the commute pass and leisure stops all order stops this way.
- An Outstanding rating counts as a statue for that company's station ratings in the town. A town that likes a company
  (Excellent, with a passenger link) looks for satellite sites by its stations 2 steps in 32.
- Code: `docs/peeps-towns.md` Town mood and ratings.

## Town character
- Each town has a saved character set after industries are placed, aimed at country 35%, trade 20%, works 15%, resort
  12%, port 10%, university 8%. University towns are mid-size river and plain towns, never neighbours. A town founded in
  play takes the first character its map is short of and its place fits. A hamlet or satellite takes its parent's.
- Patience in peep minutes is country 45, resort 40, port 30, works 30, university 30, trade 20, doubled under 1,000
  residents and halved from 5,000. A university town holds its campus from founding (user, 2026-11-16). Wishes by
  character are on [council.md](council.md).
- Code: `docs/peeps-towns.md` Town mood and ratings.

## Moving house
- A town clearing a home for a store, office, clinic, passage or promenade sends its people to container homes at its
  edge. They keep their jobs and leave the map after 30 peep days without a new home. Renewal people leave the map.
- A town shedding a home sends its people to a container camp in the best town within 45 minutes door to door, with
  Needs met from 75%, growth not held, never a town they left. With none in reach they leave the map.
- A city growth step with no free plot goes to a sleeper town, and 1 step in 8 from 5,000 residents. A sleeper has at
  most half the city's residents, Needs met from 75% and stops that reach city jobs in 45 minutes. When the sent home
  fills, city workers who need a ride from there take its places and newcomers take their old city places.
- A mover keeps its job, age and habit. Moves never go toward a job, and some people still vanish (user, 2026-11-19).
- Code: `docs/peeps-towns.md` Needs loop.

## Town sprawl
- Houses thin out toward the edge, to a 1 in 8 plot chance from 1.25 times the house count. Gardens stay grass, and jobs
  gather in the centre. A boxed-in town under 5,000 fills a garden after 70 failed home tries, then cuts a street
  through a house after 70 more.
- A town past 2,000 residents (a city past 1,000) keeps a satellite plus one per 4,000, up to 4. 1 step in 32 looks for
  a site 16 or more tiles out, by a station up to 4 links away, else a road. 1 step in 4 grows a satellite. It merges
  back when thinning reaches it and gives up after 32 idle steps.
- A town past 1,000 keeps a hamlet plus one per 4,000, up to 4, found 1 step in 64 past the satellite band with 2 to 7
  houses, its own name and rating. "Big towns found hamlets" is on by default. Roads are on
  [world-generation.md](world-generation.md).
- Code: `docs/peeps-towns.md` Town sprawl.

## Day and night look
- Client only, never game state. A setting turns it off, and midnight brightness runs 30% to 80% (default 65%).
- Dark starts at 20:00, is full 22:00 to 4:00 and gone at 7:00, a blue grey grade on map views only, never black. Lights
  are lit windows, pools at lamps, houses, platforms and stops, and a cone ahead of moving vehicles.

## Open
- Weekend closing of a workplace with no original house, holiday chance and length (default), `weekends-and-summer.md`.
- Festival crowd margin of 60 minutes (default), `festivals.md`.
- Tourism strengths and reaches (defaults), `tourism-and-long-trips-step-a-stage-4.md`.

## Decisions
- [Peeps from houses](../design/peeps-from-houses.md)
- [Peep trips, step A stage 1](../design/peep-trips-step-a-stage-1.md)
- [Peep demand, step B](../design/peep-demand-step-b.md)
- [Exact destinations](../design/exact-destinations.md)
- [Leisure trips, step A stage 2](../design/leisure-trips-step-a-stage-2.md)
- [Family visits, step A stage 3](../design/family-visits-step-a-stage-3.md)
- [Night shifts](../design/night-shifts.md)
- [Tourism and long trips, step A stage 4](../design/tourism-and-long-trips-step-a-stage-4.md)
- [Town mood, step A stage 5](../design/town-mood-step-a-stage-5.md)
- [Ratings per company](../design/company-ratings-per-company-target.md): per-company rides and food target.
- [Liked companies](../design/company-ratings-liked-company-order.md): peeps prefer liked companies.
- [Growth, statue, window](../design/company-ratings-growth-statue-ui.md): town growth toward liked companies, the
  statue, staffing and the window.
- [Moving house](../design/moving-house.md): people changing homes, sleeper towns. Read before changing where a removed
  home's people go.
- [Town character](../design/town-character.md): the character generation gives a town, its wishes and wait patience.
- [Weekends and summer](../design/weekends-and-summer.md): the 7-day peep week. Read before changing who goes out on
  which day.
- [Universities](../design/universities.md): the student age and city universities.
- [Civic buildings](../design/civic-buildings.md): town halls, churches, post offices, libraries, police, fire and
  offices by town size. Read before changing what jobs a town holds.
- [Peep ages](../design/peep-ages.md): kids and retirees. Read before touching who works or goes to school.
- [Passenger trips that follow the lines](../design/passenger-demand-rule.md): why a served town read underserved, honest
  miss labels, class runs timed by the quickest links. Read before changing a class run's fit or a miss kind.
- [Festivals](../design/festivals.md): a yearly pull, evening crowds and news.
- [Festival nights](../design/festival-nights.md): agreed, not built, crowds until 05:00 and New Year's Eve.
- [Longer peep day](../design/longer-peep-day.md): 20-minute days, walking pace, faster vehicles, fares and buying
  rescaled. Read before changing the clock's tick rate or a vehicle's pace.
- [Day and night](../design/day-and-night.md): grade and lights on the peep clock, code only.
- [One clock](../design/one-clock.md): JGR's minutes clock tied to the peep clock.
- [Town sprawl](../design/town-sprawl.md)
