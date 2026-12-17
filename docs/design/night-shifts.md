# Night shifts (2026-10-05, commit 8dddef9)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- A few workplaces run round the clock, so a small share of workers works nights and the night stays calm. Until hospitals (town needs) and industry workers exist, the town buildings that stand in are:
  - hotels, with a quarter of their jobs at night
  - big offices (tall, large and modern office blocks), with 5% for security and cleaning
- Central European Towns names its houses after neither role nor look, so its buildings have no night jobs.
- A peep taking a job works nights as often as night jobs are among the open jobs there. A save from before night shifts hands them out on load the same way, and moves a new night worker's morning departure to that night. One at work on a day shift at load works the night too, once.
- A night worker leaves between 21:00 and 23:00, works 8 hours plus up to 1, and gets home around 6:00 to 8:00. It goes
  out in the afternoon instead of the evening, leaving 13:00 to 15:30 as often as its habit says, and is home by 20:00.
  One home late still leaves for work that night, while the window is open.
- The employer takes care of a night worker the network fails, so a broken line at night costs the player fares, not stranded peeps:
  - With no planned ride from home or from work, the employer drives it at once. The town figures count the trip as wanted but not carried.
  - When a ride falls through on the way, the employer picks it up after an hour, unless the peep can walk the rest.
  - The car runs at a 160 km/h train's pace, so a good line is never slower.
  - On its way to or from work it loses no happiness, never skips a day and is never stranded. Afternoon outings get no such help.
  - A night worker sets off with a ride there even when the plan has none back.
- A night bus is an ordinary line. The commute pass counts night workers like day workers, so the plan routes them over whatever line serves their stations.
- Measured on the 4-AI save at day length 24, 3 months: 6.1k night jobs (1.8% of town jobs) in 480 workplaces, 1.7k
  filled (1.2% of workers), since vanilla towns hold more jobs than residents. The employer drove 122 trips and picked
  up 44 peeps. Cost 24.9 us per tick, the same as without night shifts.
