# Company ratings: per-company rides and food target

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Replaces the shared target of the Town rating rules above: each company's rating with a town follows its own service
there, as in vanilla. The town mood stage gave every company with an active station one target, so a rival's good
service lifted a company and its misses pulled it down. The user plays one company with a friend, may compete with the
friend in two companies later, and wants this right for AIs. The user picked per company, the two halves, the food
measure, the preference for liked companies, towns growing toward them, the statue and the staffing rule. The numbers
are defaults unless the user objects.
- Rides and food are separate halves of a company's target, so either kind of line lifts the rating and the top takes
  both. Each half is worth up to 250 above the 500 floor: either alone reaches 750, inside Excellent, and both reach
  Outstanding. The rides half gives 3 fifths to the needed rides and the rest to the wished ones (decided 2026-10-09,
  below).
- Each half counts the company's part of what the town needed. Rides: the needed rides its vehicles delivered, out of
  all the rides the town's peeps needed. Food: the shopping trips that found food the company delivered, out of all the
  town's shopping trips, so it rewards feeding the town, not tonnes hauled to it. A town where nobody shops reads the
  share of its grocery shelves holding the company's food, so an unfed town of any size gives no food half. A
  one-company game reads as the town's mood, and another company's failures cost nothing, since a ride it botches would
  have been a miss without it.
- A shopping trip that needs a ride counts in the rides half for its carrier. An empty shelf counts in the food half.
- Growth and the needs loop still read the town's Needs met share, work and shops together. The stranding debt, the rescue bonus and the grudge stay.
- Built 2026-10-09 (jgrpp 065af63, window f06267d), with the Local authority window rows (REDESIGN.md). Each met leg
  also counts in the part of the company whose vehicle last carried the peep, under the town whose figures count the
  ride. Each shopping trip that found food counts in the parts of the companies whose deliveries stocked it, by their
  share of each shelf. A shelf keeps each company's part of its stock, and selling or spoiling shrinks every part alike,
  since the parts are not kept by age. Both are saved (PEEP v26) and go into the tick digest. A merger hands the gone
  company's parts to the company that took it over.
  - The rides half runs the shared target's curve on the company's shares, halved: nothing up to half the needed rides,
    150 at 95%, and wishes from 25% to 75% add the last 100. So a one-company town reads its own figures, and gets half
    the old target's rise from rides. The food half follows the food share straight. A shopping trip that missed its
    ride counts only in the rides half, by its legs, so the food share counts the trips that reached a grocery or found
    none with food in reach. The shelf share counts as one more trip, so it carries a town where nobody shops and fades
    as trips come in.
  - Measured on the standard save at day length 28 over 8 months, with new companies' plane lines and food fed through
    peeps_feed. Fenttown, 1,900 residents below its founding size, so nobody shops, served alone by company 5 with its
    bread on the grocery's shelf: the company's figures equalled the town's every month, needs 100%, wishes 55 to 65%, a
    quarter of the shelves held, and its rating climbed 40 a month from 460 to 740 toward 782 to 791.
  - Lunfingfield, its founding size cut to 60% so a third of its residents shop, with company 5 flying its rides and
    company 6 flying bread and fed the other foods: company 6's food share read 58 to 68%, a food half of 145 to 171.
    Company 5's rides half stayed 0 for 3 months while shoppers past the grocery's walk with no stop near home missed
    rides nobody offered (needs 17 to 33%), then rose to 54 to 122 as those faded. Each rating followed its own aim.
    Pradingtown, its founding size at 80%: company 5's rides half read 75 to 137, aim 575 to 637. Company 1, which took
    over the food company in a merger in month 4 with its food part (343 to 345), read a food half of 86 to 98, aim 586
    to 598.
  - Trafingley and Drefingbridge, served by companies 7 and 8 from airports side by side until company 8 parked its
    planes in month 3. Against the same run without the parking, company 7's needs share read 820 against 737, 744
    against 716 and 907 against 720 in Trafingley, and 484 to 898 against 190 to 304 in Drefingbridge, and its ratings
    stayed at or above the run without (606 against 579, 540 against 500). It owed 2 points for a month for peeps it
    carried out whom the parked line stranded on the way back, since stranding bills the last carrier. Company 8 drifted
    down 40 a month with its debts.
  - A merger of the food company into a company with a rating but no station moved its food part and its share of 33,000
    resident-days of bread to the successor, and peeps_check stayed clean. A dedicated server and a client in company 5
    stayed identical through 6 months at day length 4 from the 8-month save, with both towns fed for two companies each
    month, ratings set and every intake closed on the way, and through 4 more on the build after review, which added the
    shopping legs and trips to the digest. The standing sync test (16 months at day length 1) and play test passed, and
    the bench took 5.04 s against 3.76 s for stock JGR on a machine busy with other runs.
  - Known: a company whose food fills a grocery's shelves until the intake stays closed 20 days stops unloading, goes idle
    and drifts to Mediocre whatever its food half (seen only when peeps_feed overfilled a shelf). Shoppers past every
    grocery's walk with no stop near home hold every company's rides half down, though no line could serve them. In a
    town where every shopper must ride and none gets one, the food share falls back to the shelves, so a freight-only
    company can hold a full food half there. A stray swept off a station's waiting cargo credits the station's owner,
    which on a shared station may not be the carrier. Spoiling old milk of one company takes from every company's part
    of the shelf.
  - Decided (user, 2026-10-09, to build): the rides half is linear in the company's shares, 150 for all the needed rides
    and 100 for all the wished ones, so two companies splitting a town's rides evenly each get about half, and a
    one-company town reads above the old curve below 95% needs. The curve gave both nothing at an even split, and three
    companies on equal shares never earned a rides half.
  - Built 2026-10-09 (jgrpp 0cd5366): the rides half is 150 times the needs share plus 100 times the wishes share, so
    wishes count whatever the needs read. The cause rows of the town and Needs windows still go blank from 95% Needs
    met and 75% Wishes met. Tested on the standard save at day length 28 against the build before, with peeps_part
    setting each company's parts against wants too large for real rides to move and every rating reset to 500, rides
    half before and after: three companies on equal shares (town 10, ChooChoo and two plane lines) 0 and 83, two on an
    even split (town 92) 0 and 124, one company with every ride (town 200) 250 and 249 beside one with none at 0 and 0,
    one company alone at 80% needs and 40% wishes 100 and 160, at 95% and 25% 150 and 167, half the needs and no wishes
    0 and 74, wished rides only 0 and 99. Each rating moved 40 a month toward its aim and stopped there, and the Local
    authority window's arrows and percents matched the aims. In the month before the parts were set, the two plane lines
    sharing town 92's rides read 50% and 52% needs, a rides half of 0 and 6 before and 106 and 111 after. Near full
    service the line reads below the curve: 95% needs and 75% wishes give 217 against 250, so a town served that well
    rates a company Outstanding only once its food share passes a third, where a fifth did. A dedicated server and a
    joining client stayed identical through the standing 16-month sync test, and the play test passed.
  - Resolved by the build of 2026-10-10 below: a company's shares counted one more ride as met, as the town's do, so a
    company whose active station carried nothing read about one in the rides wanted plus one of each share. That gave 4
    points in town 55, wanting about 50 needed and 75 wished rides, and 22 in a town wanting 10 of each. The curve gave
    it nothing below 50% needs.
  - Decided (user, 2026-10-10, to build): a company's shares keep the extra ride the town's count, but meet it at the
    company's own rate over all the town's wanted rides, as the food share meets its extra trip at the company's shelf
    share. A company that carried nothing gets no rides half, one that carried every ride reads full, a town that wanted
    no rides reads full for every company, and in a town that wants wished rides but no needed ones the needs part
    follows the company's wished rides. Dropping the extra ride was picked first and replaced once building it showed
    the free part below. The cause rows keep their marks, 95% Needs met and 75% Wishes met.
  - Found building the first form (2026-10-10, not committed): a share nobody wanted reads full, so in a town that
    wanted wished rides but no needed ones every active company keeps the needed part's 150, whatever it carried. On the
    standard save, whose towns sit below their founding size and mostly walk to work, that held for 55 of 113 active
    company rows at load, none of which had carried a ride, and a month later for 45 of 118, reading 195 on average
    against 111 without the free part. Without the extra ride, any trace of a needed ride nobody carried takes the 150
    away: a month in, towns 203 and 341 held 0.4 and 0.1 needed rides, so the companies that carried a quarter of the
    wished rides there read 24, against 174 with no trace, or 59 from their wished rides alone. And since a company's
    part is dropped below a sixteenth of a ride while the town's want lingers, a company that carried the town's last
    needed rides reads none of them for up to 6 peep days, until the want reaches 0. Options: 1. as decided. 2. A share
    nobody wanted reads as the company's other share, so a company that carried every wished ride reads 250 and one that
    carried none reads nothing, though a trace nobody carried, or a lingering want, still takes up to 150. 3. Keep the
    extra ride, but count it met at the company's own rate over all the town's wanted rides, as the food share meets its
    extra trip at the company's shelf share: nothing for a company that carried nothing, full for one that carried
    everything and for a town that wanted none, and a trace moves the half by about its size, 10 points for 0.4 rides in
    town 203. The user picked 3 (2026-10-10).
  - The rule as decided, against the build before, at load on the standard save with `peeps_part` setting the parts and
    the rides wanted: a company with no rides beside one with all, in a town wanting 10 rides of each, 22 and 0, and 125
    and 0 at 1 ride, the other 250 both times. A town wanting none: 250 before and after for one company and for both of
    two. One company at 95% needs and 75% wishes: 218 and 217 at 20 rides wanted, 217 both at large wants, cause rows
    identical. Two on an even split: 136 and 125 each at 10 rides, 125 both at large wants. The food share has no free
    part: its extra trip counts at the company's own shelf share, so a company with no food on the shelves reads none.
  - Built 2026-10-10 (jgrpp a22091a): each share's extra ride counts met at the company's rate over all the town's
    wanted rides, needed and wished together, in whole numbers rounded once per share. A company's part now fades until
    it reaches 0, as the town's counts do, or until its town's mood is dropped. It was dropped under a sixteenth of a
    ride, so the company that carried a town's last rides read none of them while the town's want faded on for up to 6
    peep days. The parts still round down apart and reach 0 first, so a town whose every ride count is under a sixteenth
    of a ride wants none. Rides half before and after, at load on the standard save with `peeps_part` setting the parts:
    the user's example in town 48, wanting no needed and 10 wished rides, 204 and 125 for company 1, which carried 5
    wished rides, and 159 and 0 for company 2, which carried none. The figures of the rule as decided above came out the
    same, but the even split at 10 rides read 124 for one company, since `peeps_part` rescaled its wished part to 1279
    of 2560. With a quarter of 450 wished rides carried and a needed trace nobody carried, town 203 at 0.4 rides read
    132 and 51, town 341 at 0.1 rides 161 and 58, and town 290 with no trace 175 and 62. A company that carried nothing
    read 237 and 250 in a town wanting 0.05 rides of each, every count under a sixteenth, and 226 and 0 at 0.1. All 113
    active company rows carried nothing at load, since the save predates the companies' parts, and 99 read a rides half
    before, 89 on average, and none after. A month in, 16 of 118 rows carried nothing and all 16 read a half before, 113
    on average, and none after. Two months in, 18 of 126 did, all 18 before and 1 after, in a town wanting no rides at
    all. The lingering want, at day length 7, a peep day a month: company 1 set to carry town 10's one needed ride and
    none of its wished rides read 150 every month before. After, it read 75 when set, then 62, 49, 38, 29, 21, 15, 11,
    7, 5, 3, 2, 1, 1 and 0 as the want faded. Company 3, which also carried a quarter of town 11's wished rides, read
    174 every month before and fell from 118 to 74 after, heading for the 62 its wished rides give, until its AI went
    bankrupt in month 7. Ratings moved 40 a month toward the new aims. In Tredworth's Local authority window for the
    town 48 case, the Rides column read 81% and 63% before, both heading for Excellent, and 50% and 0% after, with an
    arrow on the first company's row only. A dedicated server and a joining client stayed identical through the standing
    16-month sync test, the play test passed, and the bench took 4.01 s against 3.18 s for stock JGR.
  - Known: an active company that carried nothing in a town wanting only a trace of rides reads no rides half until
    every count of the trace fades under a sixteenth of a ride, then 250, since a company that carried nothing reads
    none and a town that wants none reads full. Its aim jumps 250 and the window's arrow flips, though the rating still
    moves 40 a month. Companies that split a town's last rides read their split until that point, then 250. Nine or more
    companies splitting them alike read 0 for a day or two first, from the parts' rounding, found by simulating the
    fade.
