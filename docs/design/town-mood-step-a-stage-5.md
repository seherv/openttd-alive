# Town mood, step A stage 5 (2026-10-06, commits fc3f064 to e1c8276)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Fills in the Town rating and Stranded peeps rules above. The user picked the stranding scale, the step and the grudge, the rest are defaults unless the user objects.
- Each leg that needs a ride counts once, when it ends. It is met when the peep gets there by ride, unmet when skipped,
  failed or walked home after stranding. A skipped trip counts both legs unmet. Walked legs count nothing. Counting at
  the end keeps the share from dipping every morning while commuters ride.
- Needs are Work, and Shops once stores keep stock. Wishes are Outings, Family and Trips. Each town keeps a met and a
  total per kind that halve every 2 peep days, saved. A share counts one more ride as met, so a town that wants hardly
  any rides reads near 100%, and one miss in a village does not read as none met.
- Each failure also counts under a cause and a subject, like no route to Ashby or beds full in Lenford, fading the same way. A cause row shows the biggest reason, its misses summed over the towns they name (cause row wording, below).
- The rating target is 500, the starting rating inside Very good, while needs are under 50%, rising to 800 (top of Excellent) at 95%. Past 95%, wishes from 25% to 75% lift it to 1000. Poor coverage never costs a serving company rating, only stranding does.
- A company with an active station in the town (a load or unload in the last 20 days) moves toward the target by 40 a
  month, picked by the user, so the start reaches Outstanding in about a game year. One with stations there but none
  active drifts down by the same step to Mediocre. Below Mediocre vanilla's slow climb stays, so cutting trees still
  costs.
- Each stranded peep-day costs the stranding company 1000 / residents rating points with the peep's home town, residents
  floored at 200, picked by the user. Stranding a tenth of any town for a day costs about 100. The loss takes effect at once
  and adds to a debt for that town and company. The debt halves every 2 peep days, the rating gets back what fades, and
  the monthly step aims at the target minus the debt. When a merger gives the buyer the sold company's rating in a town,
  the debt goes with it, and where the buyer keeps its own higher rating, it keeps its own debt.
- Each stranded peep-day also costs the fare of a 20-tile passenger ride. Another company that brings a stranded peep
  home earns half of one day's cost in money and rating, so the penalty stays above the bonus. A ride brings it home
  when it lets the peep off at its stop or within walking range of home, and the rating bonus is at most half of what
  the stranding took, so a rating already at the bottom earns its rescuer nothing.
- Grudge, picked by the user: when a peep picks its stop, a station counts 1 tile farther per 50 points its owner's rating with the peep's home town sits below 500, 10 tiles at Poor. The commute pass orders stations the same way, so demand plans the stops peeps use.
- A missed wish costs 1 happiness.
- Visitors are peeps who live elsewhere, visiting the town or staying over. Commuters at work are not visitors. The commute pass counts them, so the figure trails by up to about 3 peep hours.
- The town window (REDESIGN.md Town window) adds visitors to the population line, then Needs met and Wishes met, each
  over a cause row with the biggest miss, counted in rides like the shares, so a skipped day counts 2. A cause row stays
  blank from needs at 95% and wishes at 75%, where a row naming a few stray misses would read as noise (user,
  2026-10-10). Shares show whole percents, rounded down, so a blank row never sits under a share that reads below its
  threshold.
- The Needs window (REDESIGN.md) shows residents, jobs and visitors, each kind's share and cause under Needs met and
  Wishes met, and beds taken. Jobs are summed over the town's buildings every 100 frames while the window is open, since
  nothing else needs a town total. On a 4096 map with 100k buildings one sum takes up to about 3 ms.
- Cause row wording, built 2026-10-09 (jgrpp 06d7f3f, user, first play test). Rows grouped misses by reason and town, and a town's own rides name it, so Bobridge, 4,531 residents with 14 bus stops, read "no station near Bobridge" for homes with no stop and "no route to Bobridge" for rides inside it.
  - A ride skipped for a missing stop near home reads "no stop near their homes", one at the far end keeps "no station
    near Ashby". It is its own reason (`XSLFI_PEEPS` v23). A v22 save's misses don't say which end, so its family
    visits, which only ever missed near home, load as the new reason, and its commutes and shopping trips keep theirs.
  - No route and no ride back inside the row's own town read "no route across Bobridge" and "no ride back across
    Bobridge", a cause apart from the same reason to other towns. A ride back that finds no route after a night shift or
    a guest's outing reads no ride back from the town it starts in, where it read no route to the town it heads for,
    which named the row's own town for every one.
  - Other misses of one reason sum over the towns they name, and the row names the town with the most, "no route to
    Grinpool and 11 other towns", counting the towns that still hold a whole ride or a shopper short of one food after
    fading, or "no route to 12 towns" when the row is too narrow for the name. Food keeps its rule (Needs loop, the
    shoppers item), against ride causes now summed over towns. The Needs window widens from 617 to 757 px at the user's
    175% scale, so its rows fit the town's own name and "and 99 other towns". The longest generated town names, about 30
    letters, still cut off with an ellipsis in a single-town row.
  - The user's first play save, loaded: Bobridge's Wishes and Family rows went from "246 rides skipped, no station near
    Bobridge" to "no stop near their homes", Needs and Work from "7 rides skipped, no route to Bobridge" to "no route
    across Bobridge", and Outings to "no ride back across Bobridge". A month on Family read "160 rides skipped, no route
    to Lewisston and 22 other towns". Two months on, 314 of the map's 351 rows read "no stop near their homes", 10 a
    town and others, 7 across their own town. On the standard save with the station most guests sleep near cleared,
    Nadingbury's Outings row read "198 rides skipped, no route across Nadingbury" before return rides named where they
    start, and then "197 rides skipped, no ride back from Tredingham and 1 other town".
  - The shoppers item names the row's cause, so it sums over towns too. The standard save fed four foods, then cut off,
    for 6 months, kept identical game state against the build before, with the same 56 items, 2 of them 8 days later
    while "found no food" summed over 3 towns held the row until milk overtook it. The standing sync test (16 months)
    and play test passed, and the bench took 3.87 s against 3.01 s for stock JGR.
  - Known: a missing station at the far end inside the town's own area still reads "no station near <its own name>". It topped no row on either map.
- People news (REDESIGN.md News): a hamlet item, and a stranding item only to the company that stranded the peeps, when
  one of its stations held at least 10 of them over a peep day. It names the longest wait, and peeps stranded away from
  a station count near the nearest town. At most one item per town and kind every 30 peep days. Neither the counts nor
  the gaps are saved, since news is not game state, so a load or a joining client starts fresh.
- The growth cause row waits until needs drive growth.
- Commits: shares, causes and visitors (saved), then rating, stranding cost and rescue bonus, then the grudge, then the town window lines, the Needs window, and the People news type with the hamlet and stranding items.
- Shares, causes and visitors measured on the 4-AI save at day length 24 over 6 months: at the end work rides got there
  94% of the time, outings 99%, trips 71% and family visits 3%. Family visits count even with no way there, and most
  peeps on this save have no station, so the top wish miss in most big towns is no station near the town. The 5 biggest
  towns read needs met 3% to 100% and wishes met 0.2% to 56%. The 3% town's commuters ride AI trains that hold them past
  the 3-day sweep. 1.6k peeps were out in other towns, 0.9k of them staying over. Cost 30.8 us per tick, against 35.2
  for the stage before. peeps_check stayed clean, and the end save reloads with the same shares, causes and visitors.
- Ratings measured the same way: ratings that vanilla had raised to 1000 came down at 40 a month toward their targets.
  The target is 800 in towns whose needs are met but whose wishes are not, and 500 in the town whose commuters ride the
  trains that hold them. 7.1k stranded peep-days were charged, leaving 127 debts of 1 to 15 points, since a few stranded
  peeps in a town of 2,000 or more cost little. No company brought home another's stranded peeps, since the AIs serve
  different towns, so the rescue bonus is not yet seen in play. Cost 31.6 us per tick. Clearing the station with the
  most peeps waiting and the one most guests had their bed near in month 2 took the debts from 2.3k points to a peak of
  4.3k in month 4, and they faded to 1.3k by month 6, against 1.4k without the breaks. peeps_check stayed clean, and the
  end save reloads with the same ratings and debts. A dedicated server and a joining client stayed identical through 14
  months at day length 1, ratings and debts included. Merging company 4 into company 1 in month 4 gave company 1 company
  4's rating of 871 in one town along with its debt of 9 points, and dropped company 4's debts where company 1 kept its
  own higher rating. The merge the other way kept company 4's own debt where its rating was the higher one. peeps_check
  stayed clean through both.
- Grudge measured the same way: ratings already under 500 on the AI save moved 177 ride searches to another stop over 6
  months. On a 256 map where two companies fly the same three towns, setting one company's ratings to the bottom in
  month 2 moved 65 ride searches to the other company's airports by month 4. Setting every company's ratings to the
  bottom moves none, since the order stays the same, but the save's AIs then stop building in those towns. The cost is
  within the noise between runs of one binary, at most about 1 us per tick. peeps_check stayed clean.
- People news measured the same way over 4 months: 8 hamlet items and 1 stranding item to company 1, "14 of your passengers stranded 1 day at Wrafingbourne". Both kinds show in the thin newspaper style with a view of the place.
