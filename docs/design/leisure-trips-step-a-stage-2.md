# Leisure trips, step A stage 2 (2026-10-04, commit 5c98a74)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Each peep gets a habit when it moves in: 70% regular, 20% outgoing, 10% partygoers. Apart from the habit, 10% of peeps
  are night owls with a broken sleep schedule, which shows only while they have no job. A save from before habits hands
  them out on load. A save from before night owls (v10) draws them afresh, and its old night owls stay partygoers.
- A worker home from work goes out in the evening, leaving from 18:00 to 20:30. Regular peeps go 1 evening in 5,
  outgoing ones 2 and partygoers 3. The peep clock has no weekends, so these are rates per 5 workdays. A worker goes
  only when the evening comes before its next morning departure, so a peep home in the small hours still goes to work.
- Peeps without a job plan each day before it starts and go out on half of days. Most leave between 7:00 and midnight, night owls between midnight and 7:00.
- A visit lasts 1 to 3 hours, then the peep heads home the way a commuter does. A skipped outing costs no happiness, but the town figures count it as unmet demand.
- The commute pass counts expected outings a day at the passenger station nearest each home. Link graph jobs copy at spawn, for each node, its outings, its mass and its reach, and save them in LGRJ.
  - Mass is the residents and jobs of the buildings the station covers. A building that several stations of the graph cover is split evenly between those that accept passengers, so an area pulls as hard with many stops as with one.
  - Reach is 60 minutes times the square root of the town's residents in thousands, at least 30 minutes.
- The job thread finds, for each origin, the shortest ride out to every node and back, over links as vehicles timed them
  (30 ticks a tile on an untimed link). It looks no further than 14 hours there and back, the longest an outing can
  take, which also bounds the search on big graphs. A place with no ride back is no choice.
  - A place pulls by its mass times reach² / (reach² + t²), where t is half the ride there and back.
  - The origin's own mass, plus places within walking range of its station, form the outing near home.
  - The 16 places that pull hardest are kept. Each gets demand both ways, its share of the outings and at least 1, so the plan gives a route to peeps who draw it.
  - When the job finishes, each station gets a table of places, weights and ride times, saved with the peeps.
- A peep draws from the table of the station nearest its home. A place by ride counts only when the peep can get there
  and back with time for the longest visit before midnight, so far places drop out as the day goes on. The area near
  home always counts. A peep who walks out late cuts the visit short to be home at its own time in the last hour before
  midnight, staying at least 5 minutes, so one who leaves in that hour may be back a little after. Night owls without a
  job ignore the clock and draw from the whole table.
  - A place within walking range of home is walked to. Any other needs a ride there and one back, as a commute does.
  - An outing near home walks to a random workplace within walking range other than the home. With none, the peep stays in.
- Known gaps:
  - Demand gives every choice its share as if every outing could draw it, while evening outings only reach nearby places.
  - The planner folds places by distance from the origin station, but the peep measures from home, so a few outings walk where the plan expected a ride.
- Measured on the 4-AI save at day length 24, 6 months, against the same months without leisure:
  - Outings: 2.1M near home, 10k on foot to a station's area, 60k by ride, 32 dropped for want of a ride, 44k stayed in with nowhere near. 20.5k outings a day counted at 228 stations, and the tables hold 5.6 places on average.
  - Boardings 0.48 per tick against 0.12. Towns made 29k passengers in the last month against 6.8k, so about 0.55 per tick reach a station, a sixth of what vanilla houses send on this save.
  - Cost 18.4 us per tick against 10.6, with the peak unchanged at 393 us. Near-home searches read workplaces from an
    index of 16x16 tile blocks, 0.4 us each. Scanning the walking range took 1.8 us and doubled the leisure cost, and
    random tile tries missed 67% of the time, since only 4% of tiles near a home hold a workplace.
  - Job spawn on the largest graph (148 nodes) takes 0.3-0.4 ms on the main thread. The planner takes 0.3 ms on the job thread.
  - peeps_check stayed clean every month. After a save and reload the peep state was identical. A dedicated server and a joining client stayed identical through 6 months at day length 1, most of a peep day.
- Habits and the wider windows (commit 998b7a0), same save and months: 2.38M outings near home and 48k by ride, against
  60k before, since late outings have no time for far places. Boardings 0.42 per tick. Cost 18.6 us per tick and 446 us
  peak. Cutting late visits to end exactly at midnight first woke 15k peeps on one tick, hence each peep's own time in
  the last hour.
- Night owls split from partygoers (commit 9443b4f), 3 months on the same save: outings, family visits and cost match the build before within run-to-run noise (25 to 26 us per tick for both).
