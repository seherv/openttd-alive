# Job scale: how many people each workplace employs

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Read before changing how many jobs an industry, depot, station or driver count holds.

## Raised (user, 2026-11-16)

"both depots and industries need more workers to keep more people employed and move more people in the map. these
numbers are kinda small so far, i don't know if 20 people in a factory are enough honestly."

## Round 1 attack (2026-11-16)

- There are people to fill more jobs: on the standing save 71k of 125k job seekers have no job
  ([jobs-online.md](jobs-online.md)).
- A primary makes its crew's filled share of its production
  ([industry-workers-step-a-stage-6.md](industry-workers-step-a-stage-6.md)), so more jobs per industry make it harder
  to fill, and a short one makes less or calls contractors. More jobs move more people only where the network brings
  them in.
- Drivers barely move the count: the standing save's vehicles need about 2,000 drivers, 3% of its jobless. Waiting
  for them is no reason to wait (corrected in round 2).

## Round 1 directions

- A, measure after drivers are in (my pick). Count employed against job seekers and commute trips on the standing save,
  then pick each kind's factor from that number.
- B, raise every industry and depot now by one factor, before the driver numbers are in.
- C, size each industry type to a real crew, scaled down to the map's town sizes. The most work, and the numbers the
  industry set shows change with it.

## Round 2 (user, 2026-11-16)

"if the short factories are a problem we can adjust the production curve so that they aren't short with the new
numbers. and you yourself said there are tons of unemployed people, and placing lines hires people online
immediately, so what is the problem exactly?"

## Round 2 facts (standing save, month 1 of a play test)

- 127,448 look for work, 67,954 employed. 98,652 jobs in 2,737 workplaces, 30,698 of them open.
- Industries hold 32,184 jobs, 15,853 held. 940 of 1,775 are full, 420 have nobody, mean output 79% with 4,628
  contractors.
- Jobs already come to 77% of seekers. The jobless sit where the open jobs are out of reach, so more jobs at an
  unreached industry employ nobody. At the 940 full industries the count is the cap, so there more jobs hire more
  people wherever lines bring them. The save is AI-built and AIs carry few commuters, so a player's map fills more.
- The hire pass and the 10-day switch take day workers from house, store and company jobs once seekers run out
  (`HireFromHomes`, peep_trip.cpp). With industries 3 times bigger, jobs outnumber seekers, and industries would pull
  mechanics, station staff and drivers away.

## Round 2 directions: the output curve

Output is 25% plus 75% of turnout today. Examples are a mine whose jobs go from 40 to 120 with the 40 workers it has.

- A, a bent curve (my pick): 25% plus 75% of the square root of turnout. 40 of 120 makes 68%, 80 makes 86%, 120 makes
  100%. Every worker still adds output, the first ones most.
- B, a bigger crew makes more: today's crew size makes today's output and each worker past it adds as much again, up
  to 3 times today's at a full crew. More freight to carry, and freight pay needs a new balance.
- Rejected: full output at a third of the crew. The other two thirds would be only a number
  ([company-jobs.md](company-jobs.md), jobs must cost when short).

## Proposed with the curve (defaults unless the user objects)

- Withdrawn in round 5: 3 times the jobs at mines and secondaries.
- Depots get their headcount from drivers (about 3 to 4 a vehicle). Mechanics stay at 2 plus 1 per 5 vehicles, close
  to a real bus garage.
- Industry hiring never takes company staff (drivers, mechanics, station staff, HQ offices), only seekers and house
  or store workers.
- Built after drivers and vans are in, with the peep tick measured, since more commuters mean more trips.

## Round 3 (user, 2026-11-16)

"wow are you saying poaching is a real possibility? does that factor town growth in?"

- Poaching runs today on two paths. `HireFromHomes` (peep_trip.cpp) fills a new link's industry openings with
  seekers, then with day workers at home holding a house, store or company job. `MaybeSwitchToIndustry` gives each day
  worker not at an industry a 1 in 10 chance a day to move to an open industry job in reach. Its comment says house or
  store, but it takes mechanics, station staff and HQ staff too. A company site that loses one rehires seekers at once.
- It is rare on the standing save: 0 to 3 workers left a house, store or company job per log line, against 1 to 15
  seekers hired, since seekers fill most openings.
- Growth never reads jobs. A town grows on served stations and rating, waits for food and power past its founding size,
  and sprawls toward liked companies. New houses bring residents, half of whom look for work, and some bring shop or
  office jobs, so growth refills seekers only by chance.
- Asked: should open jobs in reach speed a town's growth, so bigger industries draw people rather than strip towns?

## Round 4 (user, 2026-11-16)

- Picked: curve A, output 25% plus 75% of the square root of turnout. Industries never take company staff, on either
  path.
- "not sure about open jobs driving growth, does the real world work like that too? or does that simply move people
  from smaller towns?"
- Real towns fill a new employer's jobs in three steps: locals who were not working (in Europe most of it,
  Decressin and Fatas 1995), commuters from nearby towns, then over years people moving in, mostly from smaller places
  and the countryside (Blanchard and Katz 1992, Spain's emptied interior). Jobs move people, they never make them.
- The game already models the first two: seekers in reach, and commuters on the player's lines. Moving in would make
  people out of nothing, or shrink the small towns to move them, and either way workers living by the mine stop riding
  to it. My pick is no growth from jobs: a short industry is what asks the player to carry more commuters.
- Asked: 3 times the jobs at mines and factories, on stale figures (round 5).

## Round 5 (user, 2026-11-16)

- "i agree with the 3x if you think the factor is realistic for such kind of industry. and yeah no growth from jobs"
- Agreed: no growth from jobs.
- The figures rounds 1 to 4 used (coal mine 40, arable farm 56, a factory 8 plus input) are stage 6's. The demand
  model replaced them with jobs by type from real plants of each producer's daily size
  ([town-needs-stores-demand-model.md](town-needs-stores-demand-model.md)): coal mine 120, steel mill 300, clothing
  factory 120, refinery 100, power station 60, arable farm 5, dairy farm 6. A primary's follows its production rate,
  so iron ore mines average 77 of their 120.
- They hold up against real plants. A mine digging 500 t a day employs about 30 in a European open pit and about 300
  underground (about 6,000 and 600 t a worker a year), so 120 sits between. A 300 ha arable farm runs on 5. Tripling
  would put every one at 3 times real, so no 3x. More people per plant means a bigger plant making more, which is
  round 2's B and a new freight balance.
- More jobs come from drivers (3 to 4 a vehicle, as real operators run) and from the 30,698 open jobs players' lines
  bring into reach.
- Asked: keep curve A without the 3x, or keep today's straight line, since A was picked to soften bigger crews.

## Round 6 (user, 2026-11-16)

- "okay let's keep the straight line then."
- Decided: output stays 25% plus 75% of turnout, crews stay at their real-plant figures, jobs never grow a town, and
  industries never take company staff. Only the last needs code, built in drivers step 2
  ([drivers-build-order.md](drivers-build-order.md)). Nothing else in this page is to build.
