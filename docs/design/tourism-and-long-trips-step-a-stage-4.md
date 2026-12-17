# Tourism and long trips, step A stage 4 (2026-10-06, commits 6cc3ad7, 8d3effc, 8ba94fc and 23c33c8)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Each peep draws a travel appetite when it moves in: 30% homebodies, 55% normal, 15% adventurers. A save from before tourism hands them out on load.
- Defaults unless the user objects, for how often peeps travel:
  - A worker takes a workday off for a trip on 3.6% of workdays, about 1.6 peep days a game year at day length 24. A peep without a job takes a trip on 5% of days.
  - Homebodies go half as often and adventurers twice as often. Peeps of a town without a park go half again as often.
  - A trip sets off between 7:00 and 10:00. A night worker who takes a day off skips that night's shift and sets off the next morning.
  - With no town in reach, the day goes on an ordinary outing.
- The planner gives each station one table per appetite, holding the 8 towns that pull hardest, each with its station that has the shortest ride there and back. A peep never draws its own town, which a table can hold when most of the station's area belongs to another town.
- A town pulls by its sights. Each kind has a strength and a reach in ride time one way, and fades past the reach as leisure places do. Defaults unless the user objects:
  - city: its residents, with a reach of 2 hours at 1,000 residents that grows with the square root of the residents
  - park (parks, fountains and statues): 500 each, with a reach of 45 minutes that grows with the square root of the parks
  - stadium: 3,000, reach 4 hours
  - coast and mountain: 2,000 at the height of their season and a quarter off season, reach 6 hours. Coast pulls hardest June to August, mountain December to February.
  - restaurant drawing visitors: 1,000 each, reach 2 hours growing with the square root of their count
    ([restaurant-attractions.md](restaurant-attractions.md))
- A coast town has at least 6 sea or shore tiles within 6 tiles of its centre. A mountain town has its centre at height 8 or more, or in the arctic above the lowest snow line. Both tags are read from the land each time a plan starts.
- A peep whose own town has a kind of sight pulls a quarter as hard to that kind elsewhere. Every town is a city of some size, so the city pull has no such cut.
- Homebodies travel half the reach and only where a day is enough, a ride there and back of at most 11 hours, so one that leaves at 7:00 with the longest visit is home by midnight. Adventurers travel three times the reach.
- Word of mouth spreads from adventurers. Each trip an adventurer arrives on raises its town's interest in the place. A
  day trip keeps no town, so it credits the town nearest the stop it went to. Interest halves about every 20 peep days.
  It stretches the town's reach towards that place up to 3 times, and half that at one remembered trip per 100
  residents.
- Long trips:
  - A trip stays over when its ride there and back, with a visit of 3 to 6 hours, does not fit before midnight.
  - Every town puts up 2 guests per 50 residents, and hotels add beds. A third of a hotel's people are staff and the
    rest are beds, so a vanilla hotel has 47 jobs (12 at night) and 93 beds. Towns still place hotels as workplaces, but
    only once they have 2,000 residents (default unless the user objects). Hotels already standing in smaller towns
    stay.
  - A guest books its bed when it sets off. A trip to a town whose beds are all booked is not taken, and the town figures count it as a missed wish. A guest that turns back on the way gives its bed back at once.
  - A guest stays 1 to 3 nights and goes out from its bed the way a peep without a job goes out from home, drawing from
    the leisure table of the station at its bed, with no family visits. Defaults unless the user objects: it goes out at
    once when it arrives between 7:00 and 18:00, and each morning between 8:00 and 11:00 while it has nights left, then
    comes back to its bed. On its last morning it heads home like a peep leaving work.
  - A guest's rides count in the figures of the town it stays in, whose lines carry or fail it, and its passengers come from that town.
  - A guest that cannot get back to its bed gives up the rest of the stay and its bed, loses happiness as on a failed trip and heads home.
  - A guest sleeps at least 4 hours, so one sent back to its bed during the day stays in until the next morning, and only a night that passed counts.
- Family trips and stays with family (2026-10-06):
  - A family visit whose family town the plan reaches only with rides too long for a day out becomes a trip with a stay.
    The peep sets off the next morning between 7:00 and 10:00, a worker taking the day off, and stays 1 to 3 nights like
    any guest. Family ties ignore appetite, so homebodies make these trips too (default unless the user objects). An
    adventurer's family trip spreads word of the family town like any trip.
  - The planner keeps a family town's stops past a day out only when the town has none within it, so a family that a day out reaches is never visited with a stay.
  - Any trip with a stay in the peep's family town, a family trip or a tourism trip that drew that town, sleeps at the family's 4 times in 5 and takes no bed. The rest book a bed, and sleep at the family's when the town is full.
- Hotels follow demand (2026-10-06):
  - A town counts the trips it turns away for full beds. The count halves about every 2 peep days, so it stays near the beds the town is short of.
  - Past 2,000 residents, hotels take a share of the town's new buildings that grows with the count, up to half at 100 trips, whatever chance the house set gives them. A town with no count builds none.
  - Each hotel a town starts takes its beds off the count, so a town stops picking hotels once the ones it started cover the shortfall.
  - The commute pass counts a guest's daily outing at the station of its bed, so the plan routes guests too.
  - A worker away on a trip is not at work.
- The PEEP save version moves to 12, for the appetite, the tourism counts and tables, the bookings and the interest. A
  v11 save hands out appetites on load, and its hotel workers beyond the new staff count lose their jobs. Version 13
  adds each booking's bed and nights left. A v12 save takes a sleeping guest's bed from where it lies and its nights
  from its stranded days. Version 14 adds whether a stay sleeps at the family's and each town's hotel demand.
- Measured on the 4-AI save at day length 24, 6 months, against the same months with the night shift build:
  - 18.6k day trips and 12.2k trips with a stay set off. 11.2k more were dropped because the town was full, about half of the trips that needed a bed, and 16 for want of a ride. 269k trip days became ordinary outings, since most peeps on this save have no station.
  - Guests stayed 16.6k nights. At the end, 719 were staying over and 1.9k beds were booked in 125 towns, of 12.7k beds (6.7k in hotels), with 15 towns full.
  - Workers took 112k days off, 3.9% of workdays, and spent 18.1k of them on trips.
  - Boardings 0.61 per tick against 0.47. Towns made 53.5k passengers in the last month and 33.6k reached a station, against 42.4k and 25.5k.
  - Removed vehicles took 5.5k riders off against 1.6k. Most of those are the 3-day sweep on AI trains that hold riders for days, and tourists ride long intercity lines more.
  - Cost 28 to 29 us per tick against 24 to 27 over three pairs of runs, with the peak unchanged near 500 us. The tourism decisions take about 2 us, the rest is the extra rides. A plan on the largest graph (188 nodes) takes up to 2.1 ms on the job thread.
  - peeps_check stayed clean every month. A save reloads with identical peep state, and a v11 save hands out appetites
    and runs clean. A dedicated server and a joining client stayed identical through 14 months at day length 1, about 2
    peep days with stays and check-outs. Clearing the station most guests stayed near and demolishing a guest's home
    kept the checks clean, and on a one-town map every trip became an ordinary outing.
- The review fixes, the bed raise and guest outings (2026-10-06), each measured on the 4-AI save at day length 24 over 6 months against the build before:
  - Review fixes: 1.9k guests turned back on the way out and gave their bed back at once. At the end 1.7k beds were
    booked against 1.9k and 10 towns were full against 15, and 10.8k trips were dropped for a full town against 11.2k.
    Homebody choices fell to 617 from 863 with the 11 hour ride. The town nearest the stop matched the plan's town on
    9,795 of 9,930 trips.
  - 2 beds per 50 residents: 16.7k trips with a stay set off against 12.0k, 6.4k were dropped for a full town against 10.8k, and 3 towns were full against 10. Guests stayed 23.1k nights against 16.8k. Boardings 0.62 per tick against 0.60.
  - Hotels: doubling every town of the AI save (peeps_grow 100 twice, then 3 months) left 12 hotels in towns under 2,000
    residents, all from before the change, against 72, and built 71 in towns past 2,000 against 208. 53 of the 331 towns
    past 2,000 have one. An ITL map from 1950 grew no town past 2,000 residents in 20 years, so it built no hotel,
    against 18 in its smaller towns before.
  - Guest outings: guests set off on 13.7k outings from their beds over 16.5k stays, and 59 gave up a stay. Boardings
    0.65 per tick against 0.62. Towns made 54.4k passengers in the last month and 35.7k reached a station, against 53.0k
    and 33.7k. Cost 29.9 us per tick against 28.3, with the peak unchanged near 560 us. A first version that looked up
    the stays on every peep event cost 3 us per tick more.
  - peeps_check stayed clean every month in every run, and each change's end save reloads with identical peep state. A
    v12 save loads its 719 sleeping guests as checked in and runs clean. Clearing the station with the most guests' beds
    near it (116), demolishing a hotel in a town with 119 guests and demolishing a guest's home kept the checks clean. A
    dedicated server and a joining client stayed identical through 13 months at day length 1, about 2 peep days of
    guests going out and checking out.
- Staying with family, measured on the 4-AI save at day length 24 over 6 months with temporary counters (2026-10-06, before it was built):
  - Of 15.9k trips with a stay, 181 went to the peep's family town, as did 98 of the 6.9k dropped for a full town.
    Letting those stay with family and take no bed cut drops for a full town to 6.6k. Peeps of small towns have family
    nearby and trips with a stay go far, so the two rarely meet. Day trips meet more often, 4.2k of 17.6k went to the
    family town.
  - Family visits never stay over. Of 117k dropped for no route to the family town, 2.6k had a planned ride there and back past a day visit's reach, against 2.2k visits that set off. Long family visits that stay with family would about double the family visits on this save, and take no beds.
- Family trips, stays with family and hotels following demand, measured on the 4-AI save at day length 24 over 6 months against the same months before them (2026-10-06):
  - 1,178 family visits too far for a day became trips with a stay, beside 2,310 family day visits. 1,160 of 17.4k trips with a stay slept at the family's. Trips dropped for a full town were 6.8k against 6.9k, and guests stayed 23.7k nights against 21.4k.
  - Boardings 0.65 per tick against 0.64. Towns made 55.0k passengers in the last month and 36.1k reached a station, against 53.5k and 34.4k. Cost 35.2 us per tick against 37.3 (34.2 against 33.6 over the first 3 months), no change beyond noise.
  - Most trips turned away for full beds go to towns under 2,000 residents, which build no hotels. At the end 61 towns had hotel demand, 3 of them past 2,000. Towns started 2 hotels in 6 months, since they grow few houses in that time.
  - Doubling every town twice (peeps_grow 100) and playing 6 months started 7 hotels, all in towns that turned trips away. 52 of the 313 towns past 2,000 then had a hotel, against 53 of 331 when towns past 2,000 built hotels at the house set's odds.
  - Setting the demand of every town past 2,000 to 0, 50 and 500 trips and growing each by 40 houses built 0, 3 and 8 hotels in 5 towns. At 50 trips the hotels cleared the demand. At 500 each town built 1 or 2 and kept most of its demand, since vanilla hotels stand only in a town's inner zones.
  - peeps_check stayed clean every month in every run. A v13 save loads and runs clean. Clearing the station with the
    most guests' beds near it (136), demolishing a guest's home and demolishing a hotel in a town with 139 guests kept
    the checks clean. A dedicated server and a joining client stayed identical through 14 months at day length 1.

## Checkpoint: tourism details

tourism details (see DESIGN.md Decided, Tourism, Long trips, Town rating, Family visits and Town population). Pull and
interest show in the destination view, not as Needs window rows (user, 2026-11-19,
[../ui/missed-rides.md](../ui/missed-rides.md)). Restaurant
attractions have their own page, [restaurant-attractions.md](restaurant-attractions.md). Built 2026-10-06 (commit
e18788d): family trips that stay with the family and hotels following demand. Town hotels stand further out since
2026-11-19 ([hotels.md](hotels.md) Further out).
