# Company ratings: peeps prefer liked companies

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Peeps prefer liked companies: the grudge in reverse, a station counts a tile closer per 100 points its owner's rating with the peep's home town sits above 500, at most 5. Kept small, since with ratings by share a leading company could snowball. It only matters between companies.
  - Built 2026-10-08 (jgrpp 4d67eb3). One order serves the rides, the commute plan and the leisure station, which counts
    outings and holds the leisure, family and tour tables, so the plan routes leisure from the stops peeps use too. A
    guest keeps its bed station's tables while it stays. A list sorts by plain distance unless two of its stations move
    by different amounts, about 1 list in 40 on the standard save, and only such a ride search runs the plain second
    search behind the count of moved searches in peeps_info.
  - Leisure fallback, built 2026-10-08 (jgrpp 5cfb062): a leisure, family or tour draw whose counting stop the plan has
    not reached reads the next stop in the same order whose table holds a choice it can take, so after a rating step, a
    new station or a new link peeps keep going out and visiting family from the old stop. A stop holds a leisure table
    once a plan has counted outings there and found somewhere to go, and its family and tour tables come with it. The
    candidates are the stops covering the home, so the walk is theirs. A guest reads only its bed's station. During the
    lag count and draw differ, and draws ride on a plan made for the old stop's homes. peeps_info counts the draws that
    read past the counting stop, and peeps_leisure counts peeps by the stop their draws read.
  - Counting stops, built 2026-10-09 (jgrpp 627369a): each outing, family visit and trip counts and draws at the first
    stop near home whose network reaches what it needs, as commutes pass a stop with no route. An outing needs a link, a
    family visit a station of the family town, and a trip a station of a town other than the home town and the stop's
    own, since the plan's trips leave out the town of the stop they start from. A guest counts and draws only at its
    bed's station. The network is the commute pass's reach group, the stations the passenger links joined at pass start.
    Each station is named after the town most of the people it covers belong to, as the planner names its node, so a
    stop reaches only towns the plan can name. The groups take links both ways and know no ride times, so a stop can
    reach a town only by rides longer than a draw's limit, or by one-way links. It then counts those draws, the plan
    gives it no choice for them, and they read the next stop that has one for good. On the standard save 0.6 to 0.8% of
    the peeps counting trips read a later stop, and family visits almost none. A station's own town would not do: on the
    standard save 12 of 208 stations cover mostly another town's people, and reading their own town counted 1701 peeps'
    family visits where the plan could not serve them. The tables cannot decide it either, since a stop gets tables only
    from what is counted there. The names are saved (PEEP v22), since a joining client that recomputed them would see
    other people, and a v21 save restarts the pass in progress. Family visits are now planned at stops that count no
    outings, searching as far as trips do.
  - Measured on two plane lines from town 185 at day length 28, the nearer stop with no line to town 290, over 4 months:
    outings met 161 of 172 before and 171 of 171 after, trips 223 of 240 and 290 of 290, family visits 9 of 452 and 20
    of 447, since most of its family lives where no line goes. A rating step to 1000 moved the homes to the favoured
    stop, which already held tables. When that stop's planes lost their orders, it showed no link within a month and its
    homes counted at the other stop again, with peeps_check clean throughout. On the standard save most first stops
    already reach: in one run the new rule's draws gained 19 family visits and 77 trips over 2 months against the old
    rule's stop, and lost none. Over 4 months, family visits with no route went from 117223 to 116518 and trips with
    nowhere to go from 274627 to 274246, and every guest read its bed's station. Naming the stations makes each pass
    start take 0.7 ms, about every 1900 ticks at day length 28. Peep cost on the bench 14.9 before and 14.4 us per tick
    after, and on the standard save side by side 68.4, 66.1 and 58.8 before against 68.4, 66.4 and 65.1 after over 3
    months, within the noise.
  - Measured: no rating step moved a home onto an unplanned stop, since the stop it moved to already held tables from
    homes of its own. That held for company 6 at 1000 and company 5 at 0 in both towns of the two-line save, for
    grudge-then-like steps between two new companies in Panford, and for each AI company at 1000 or -1000 in every town
    of the standard save. A new station shows the lag: on the two-line save at day length 1, a second company's airport
    opened 7 tiles from the first in Panford. That month 22 outings read the old stop, and the next month 3 outings and
    a family visit. At the following month's top 163 Panford peeps read the old stop and 390 the new one, and a month
    later all 581 read the new one. A new line in two towns with no stop before left 238 and 553 peeps with no planned
    stop at the third month's top, going out near home as before. All were planned a month later, and no draw read a
    later stop through month 13. Guests read only their bed's station in every sample.
  - The build reading only the leisure station played 6 months of the standard save identical to the build before, apart
    from the new peeps_info line. With the fallback it differs from month 3, when 5 outings and 2 family visits read a
    later stop. No peep read one at any month's top. Peep cost over those 6 months, run side by side: 67.7 before
    against 68.4 us per tick after, within the noise, since the first month, played alike by both, read 80.9 against
    87.5. A dedicated server and a joining client stayed identical through 10 months of the two-line save with company 6
    at 1000 in both towns in month 3, company 5 at 0 in month 6 and every rating at 600 in month 8, where no draw read a
    later stop, and through 3 months from a save made as the second Panford airport opened, where 8 outings and 13 trips
    read the old stop and 163 peeps did at the first month's top. The standing sync test (16 months at day length 1) and
    play test passed, peep cost read 62.8 us a tick in the play test's last month, and the bench took 4.51 s against
    3.46 s for stock JGR.
  - Measured on the standard save at day length 28 with two new companies flying Tredingham to Nadingbury from airports
    10 tiles apart in Tredingham and 4 in Nadingbury, every rating in both towns held at 500, over months 4 to 8. With
    company 6 at 1000 in both towns, its share of the riding Tredingham peeps, summed over the monthly counts, went from
    65% to 94%, its links carried 66% of the passengers against 60%, and 202 ride searches moved. At 1000 in Tredingham
    alone, Tredingham's riders went to 79% while Nadingbury's stayed at 40% against 38%, since each peep reads its home
    town's ratings. Company 5 at 0, the grudge, took Tredingham's riders to 95% and moved 528 searches.
  - From fixed tiles a station 4 tiles farther wins at 1000 and one 6 tiles farther loses. 599 adds nothing and 600 a tile, 450 costs a tile and -1000 thirty. Equal ratings and a tile only one company covers keep the plain order.
  - With liking switched off and the leisure station still by plain distance, the new code played 6 months identical to
    the build before. The grudge alone, now also ordering the leisure station, changes the standard save from month 2,
    since some homes there sit by two companies' stations with one rated below 500. Peep cost over 6 months, before and
    after run side by side in 3 pairs: 65.7 against 70.4, 72.5 against 68.2 and 73.4 against 66.2 us per tick, within
    the 5 to 10 us between runs of one build. A build without the shortcut, which sorts every list by rating and runs
    the second search on all of about 230,000 rides found a month instead of about 7,500, measured within the same
    noise.
  - A dedicated server and a joining client stayed identical through 8 months of the standard save with every company's
    ratings set in every town in months 3 and 5, and through 10 months of the two-line save with company 6 liked in
    month 2, company 5 grudged in month 5 and every rating set to 600 in month 8.

## Checkpoint: stops that reach

stops that reach a town only by rides the plan rejects (2026-10-09, DESIGN.md Company ratings, counting stops). Reach
groups take links both ways and know no ride times, so a stop that reaches a town only by rides over a draw's limit, or
by one-way links, counts draws its plan gives no choice for, and they read a later stop for good: 0.6 to 0.8% of the
peeps counting trips on the standard save. 1. Keep it, the fallback carries them (built, my pick). 2. Once a stop holds
tables, count each trip appetite and family town at the first stop whose table holds a choice for it. A stop whose rides
later shorten then stays unfound until its tables change. 3. Link graph jobs save which towns each node reaches within
each limit, for counting to test, at the cost of a ride search from every node, not only those with counts.
