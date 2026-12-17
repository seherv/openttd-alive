# Company ratings: town growth toward liked companies, statue, staffing and window

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Towns grow toward liked companies. Satellite sites already go by a station up to 4 passenger links out (Town sprawl),
  so a one-company network already draws them. From Excellent, a town looks for a satellite site twice as often by the
  stations of the companies it rates Excellent or better that serve it, and searches as before when those offer none.
  Measure with tools/townsets/sprawl.sh before and after.
  - Found building the rule as first written (2026-10-10): what a town does when its liked companies' lines offer no
    satellite site. A site needs a station in the town's band that is closer to the town than to any other, so a bus or
    train line between towns offers none. Built as written, such a town looks twice as often, passes over any other
    company's station that offers a site, and starts its satellite on a road in the band. On the standard save, 39 of
    the 97 towns with room for a satellite rate company 1 (ChooChoo) Excellent and hold one of its stations with a
    passenger link. One station on the whole map offers a site. The test ran 4 months at day length 28 with growth
    unblocked (founding sizes tripled and needs filled each month). Those towns looked in 51 of 789 growth steps and the
    other towns with room in 18 of 950. Every satellite started on a road. The map held 53 satellites with 329 houses,
    where the build before this change held 51 with 292. The options were: 1. As written. 2. The doubled chance goes
    only to the liked companies' sites. When their lines offer none, the town searches as today, 1 in 32 by any
    company's station, else a road, with the same single random draw. Liking then changes nothing until a liked line
    reaches the band (the user picked this, 2026-10-10). 3. When the liked lines offer no site, the doubled search takes
    any company's station, then a road. Read for the build: a liked company is one the town lists and rates above 600
    that serves it, with a station whose catchment covers the town's houses and a passenger link. The search follows
    only liked companies' stations, by who owns each station, not whose vehicles call there. Hamlets keep every station.
    On the sprawl.sh map no town grows past its founding size, since nothing there sells food. Measuring satellites
    there needs the founding sizes raised each month.
  - Decided (user, 2026-10-10, to build): a town that likes a company looks twice as often only at that company's
    stations that can host a satellite. When none can, it searches as today, 1 in 32 by any company's station, else a
    road, on the same single random draw. A player sees the reward as a suburb by their own stop out past the town's
    edge.
  - Built 2026-10-11 (jgrpp 0379d9f). Each growth step of a town with room draws once. A town that likes a company looks
    on 2 in 32 steps by the liked companies' stations alone, walking only their stations up to 4 links out. When those
    offer no site, the lower 1 in 32 of the same draw searches as before, by any company's station, else a road, so the
    town plants where it would have without liking. A town that likes no company runs the old code path. peeps_info
    splits the counts, and peeps_satsites lists a town's satellites and the stations each search goes by.
  - Measured on the standard save at day length 1 with growth unblocked (founding sizes tripled and needs filled each
    month). The builds before and after played 8 months identical but for the new peeps_info line. Over those months,
    towns liking ChooChoo took 1,761 growth steps, looked by its stations 113 times without finding a site, and searched
    as before 46 times. In month 9 a liked look found a site, a second satellite for Ninbourne, and the runs parted.
  - Five towns each got a new company's plane line out to their satellite band: Pradingtown, Ganingwell Ridge, Suntford,
    Kedham and Meburg. 18 runs held that company at 700 in its town and 18 at 500. Towns that liked a line looked by it
    in 2,126 of 34,451 growth steps (6.2%, 2 in 32) and searched as before in 1,007 (2.9%). Towns with no liked line
    searched in 3.1%. Liked looks started 87 satellites, and in the liked runs no satellite started by a station came
    from the search as before. Of the 90 town runs in each arm, 40% still had no satellite at their own airport after
    month 1 when liked against 57% at 500, and 18% against 38% after month 2. That is about 1.7 times as often, short of
    2 since the first days pass before the planes link the airports.
  - Wrenningwell with two companies' lines to airports 41 tiles apart, 8 runs each. With only the north line liked, all
    8 satellites started at its airport. With both liked, 4 started at each. With neither liked, 6 started at the south
    airport and 2 at the north, all from the search as before. Liking the north line until month 1, then 300, played the
    same as neither liked, since no satellite started before the drop.
  - A dedicated server and a joining client stayed identical through 6 months at day length 1 from a save holding these lines, with Wrenningwell liking both and Pradingtown liking its line for 2 months, then 300. In month 2 liked looks started both towns' satellites at the liked airports.
  - sprawl.sh with plane lines from the 4 biggest towns into their band, every rating held at 700 and growth unblocked
    each month (SPRAWL_MONTHLY). Over 10 years, before: satellites at two far airports (months 4 and 57) and one on a
    road (month 35), 3,002 houses. After: at the same two far airports (months 4 and 71, both from liked looks), 2,895
    houses. Over 20 years, before: 7 satellites with 106 houses, 1 at a far airport, 49,266 residents. After: 7 with 31
    houses, 1 at a far airport, 52,704 residents, with 42 liked looks in 710 growth steps of liking towns. Towns there
    take few growth steps, 268 among those with room in 10 years, so the runs part by chance more than by the rule.
  - The standing sync test (16 months), play test and bench passed, the bench at 4.08 s against 3.14 s for stock JGR.
  - Known: as saved, the standard save holds no line offering a site to a town with room, so liking changes nothing there until a town grows into one or a player builds one.
- An Outstanding rating counts as a statue for the company's station cargo ratings in that town (user, built 2026-10-09,
  jgrpp 504e50d). It reads the station's own town, needs the town to list the company's rating, as the Local authority
  window does, and never stacks with a real statue. The station rating tooltip names the reason when no statue stands
  (REDESIGN.md Station rating tooltip).
  - Tested on the standard save at day length 28. A station's target rose 26 when its company's rating in the station's
    town went to 1000, its rating reached it within the month, and both fell back at 800. A station covering another
    town's houses gained nothing from an Outstanding rating there, and gained the bonus once its own town rated the
    company Outstanding. A statue gave the bonus at 500, and once with Outstanding. A dedicated server and a joining
    client stayed identical through 6 months with ratings moved across the line each month.
- Staffing, once designed: workers prefer companies their town likes (user).
- UI agreed with the user (2026-10-09, REDESIGN.md Local authority window): each company's row in the Local authority
  window shows its rides and food halves as percents and the band its rating is heading for. The town window's Needs met
  and Wishes met lines stay the town's own figures, unchanged, since growth and the needs loop read them. Built with the
  ratings.
