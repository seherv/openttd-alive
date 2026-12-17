# Peep demand, step B (2026-10-02)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- A rolling pass counts min(512, N/2048) peeps per tick, so every peep is seen about every 2048 ticks (longer above 1M
  peeps). It counts each peep at the passenger station nearest its home, and each commute that rides as a (home station,
  work station) pair. A job within 8 tiles is walked (PEEP_WALK_TILES).
- A commute rides when a station covering home and a station covering the job (accepting passengers) are joined by
  current links. Graphs never split and dead stops stay in them, so the pass labels linked parts of each graph at pass
  start. Graph membership alone counted 40% more riders, on stations no live link joined.
- Link graph jobs copy their stations' commutes at spawn and save them, so a joining client plans the same demand. Step B blended a commute share into the configured demand. Stage 1 of step A replaced the blend (see Peep trips).
- Measured on the 20-year 4-AI save, 400k peeps on 632k residents, spike jobs: of 368k employed, 0.6% ride, 79% walk,
  19.5% have no station at home or job, 0.9% have stations no link path joins. Planned flow from commute stations to
  their commute partners went from 11-15% to 27-29%. Pass cost about 10 us per tick at 400k peeps and 25 us at 4M.
- Volume data for step A: 2.25k riders make about 0.3 passengers per tick (two trips per 15840-tick peep day). Vanilla
  towns on the same save make about 41 per tick and 3.2 per tick reach a station, at day length 1. The spike's jobs are
  mostly in the home town or at home, so real job placement will change the rider share.
