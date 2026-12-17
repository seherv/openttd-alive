# Peeps from houses (2026-10-03)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- One peep per resident. A house's population splits into residents and jobs by its look (src/peeps/peep_house.cpp):
  vanilla houses by building name, other NewGRF houses by the original house they substitute (ITL keeps those true to
  the look), Central European Towns by a table of its local IDs. Town population counts residents only.
- Peeps move in when a house is completed and leave the map when it is removed. A peep riding at that moment leaves when it is let off. Workers of a removed workplace lose the job, and anyone at or on the way to it heads home. Peep slots are reused lowest first.
- Half of the residents look for work. An unemployed one looks once a peep day: a random workplace with an opening
  within walking range, else the nearest of 8 random workplaces with an opening near its own station that the link graph
  joins to a different station near home. Links are enough, since the plan only routes passengers where peeps commute. A
  resident of a mixed building can work downstairs. A job is kept until the workplace closes or the peep skips 5
  commutes in a row for want of a ride, then it quits and looks again. Peeps on the way to a closed workplace turn home
  at their next stop, and a shift ends when its workplace closes. The others go out on leisure trips (see Leisure
  trips).
- A new game, a scenario or a save without peeps gets them on its first tick.
- Measured on the 20-year 4-AI save at day length 24, 9 months: 305k peeps in 12k homes, 154k look for work, 137k
  employed (89%), 135k walk to work and 2.8k ride. Boardings reach 0.06 per tick, against 0.29 with the earlier made-up
  jobs, because vanilla houses hold more jobs than residents and nearly everyone finds work within walking range. 330k
  jobs in 4.4k workplaces, 190k of them open.
- New games: vanilla houses 1.7 jobs per resident, ITL 0.64, CET in 1950 (villages) 0.11. All three keep peeps_check clean.
- House renewal (measured 2026-10-05, ITL on a 512 map, 89 unserved towns, 20 years at normal and very fast growth):
  about 50 renewals a year across the map. 3 to 4% turn a home into a workplace, and 5% leave the plot empty for later
  growth. Each renewal nets about 1 resident fewer and 1 to 2 jobs more, since newer homes often have shops below.
  Residents fell in under 1% of town-months, by 3 to 4% typically, mostly while the new house was being built. Villages
  under 250 fell up to 22% below their peak, where one house is a big share, and some ended below their founding size.
  Decided (2026-10-05): the house pick stays as it is, and the town window's cause line explains a dip, like "2 houses
  being rebuilt". When the founding-size floor is built, a town at its founding size renews only into homes.
- Cost: 10 us per tick average and 416 us peak on the AI save. A new 1024 map with many towns: 230k peeps, 8.8 us per tick, 16 months in 3.3 s against stock JGR's 2.9 s. Peep records are 48 bytes.
- A dedicated server and a joining client stayed identical for 4 months on the AI save, through house renewal and peeps riding on after losing their home.
