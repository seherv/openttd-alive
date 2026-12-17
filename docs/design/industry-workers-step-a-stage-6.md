# Industry workers, step A stage 6 (agreed 2026-10-06)

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Fills in the Industry workers rules above. The user picked the job order, the contractor share and the start crew, the rest are defaults unless the user objects.
- Slices: workers first, then the stock and intake (main input rule, warehouse cap, spoilage), then the cargodist share and refused loads finding a new buyer.
- Industry jobs come first. A job seeker takes an open industry job in reach, walked or ridden, before a house job. A
  peep with a house job checks for an open industry job in reach about once every 10 peep days and moves there. Without
  the switch nobody would look again once house jobs, which outnumber seekers, were taken, so a new line would bring no
  commuters. Nothing reads house jobs yet. If stores need staff later, that stage revisits the order.
- Contractors cover a quarter of the shifts nobody worked, so an industry nobody brings workers to runs at 25%, to make
  carrying people matter. Output is 25% plus three quarters of the turnout, so it never falls below the floor and only
  rises as workers come. Counting unheld jobs instead would let workers stuck on a broken line keep contractors away and
  take output to zero.
- New industries start with contractors in place, at map start, funded or opened, so the map produces from the first day. Later a crew short for 2 peep days gets contractors, who stay at least 10 peep days and leave a few at a time as locals and commuters take over.
- A station by an industry accepts passengers because the industry has jobs, never because it has workers, else no workers means no stop and no stop no workers.
- Job counts (replaced by real-plant figures, [town-needs-stores-demand-model.md](town-needs-stores-demand-model.md)): a primary holds 2 jobs per unit of its production rate, moving with the rate (coal mine 40, arable farm
  56, mixed farm 66, fishing grounds 16 at the start). A secondary holds 8 plus jobs for last month's input at the same
  rate per ton. In the stock slice the count follows the cargo sent to it, refused loads included, else a short crew
  closes the intake, deliveries fall, jobs fall to match and the factory shrinks to its base crew.
- Turnout is the shifts worked over the last peep day, and with the contractors it sets the next peep day's output. Primaries make that share of their production. Secondaries keep turning input into output on delivery until the stock slice, where the crew works off the stock.
- Night crews at round-the-clock industries wait for a badge in the industry set, so the first slice runs day shifts only.
- Expected slow spots: the first freight route earns a quarter of today's, and AIs, which know nothing of workers, earn
  a quarter on freight. A new line's first plan can come a few peep days late on a busy map, so its first commuters skip
  and some quit and come back. A line down for 5 peep days loses its commuters, who come back through the switch check.
- Built 2026-10-06, the workers slice (commits 662b1f2 and 9931fdc). Workers go to the industry's own tile nearest its middle, and walking range counts from there. A station by any industry accepts passengers. Crews, with their jobs, the day's shifts and their contractors, are saved.
- Output counts at most one contractor for every four shifts nobody worked, however many are on site. Without that, contractors who came while the jobs were many kept an industry at full output with no workers once its jobs shrank.
- A store calls, counts and sends away no contractors on a day it rests: a school outside a school day, any other
  office week store at the weekend (2026-12-03, [peeps-industry.md](../peeps-industry.md)). Before, each of them read
  short every rest day and made a quarter of its output with nobody in.
- A peep that quits an industry job after 5 skipped commutes takes industry jobs beyond walking range from then on only
  where the plan offers a ride both ways. Links alone send peeps to a job, so a link the plan never routes both ways
  makes the same peep take the same job again forever, even with a house job in walking range. Peeps that never quit one
  still go by links, so a new line still gets its first commuters and from them its plan.
- Measured on a new 1024 map with ITL, both of our sets and the user's town settings, seed 42, 6 months at day length
  24, no lines: 742 industries with 19.1k jobs, 26 on average. 1.2k are held by locals, 674 industries have no workers,
  and mean output is 31%. On this map job seekers outnumber house jobs (133k seekers, 77k house jobs, 72k unemployed),
  so the unemployed take industry jobs as soon as a line reaches them.
- Plane lines on the same map from two towns, to a coal mine 32 tiles out (32 jobs) and a dairy farm 25 tiles out (14 jobs), filled both with commuters in the month after the lines opened, and both ran full. The mine's coal went from 32 tonnes a month at the floor to 144.
- On the 4-AI save (vanilla houses and industries) over 6 months at day length 24: 820 industries with 14.7k jobs, 3.1k
  held, 2.6k of them by workers who left a house job and 1.1k by job seekers. Of 2.7k shifts a day, all but 59 are
  local, since the AIs' passenger lines rarely reach industries. Mean output is 43%, with 130 industries full and 585
  without workers. 28 peeps had quit an industry job and wait for planned rides. Work rides still get there 93% of the
  time, against 94% before. Cost is 33.0 us a tick against 31.5 for the build before, both run side by side.
- A save from the build before loads with a crew and contractors at every industry. peeps_check stayed clean in every run.
- A dedicated server and a client that joined it stayed identical through 16 months on the 4-AI save at day length 1, two crew updates included.
- Stock and intake slice (agreed 2026-10-06). The user picked the warehouse size, the shelf life, the job curve and the stock lines, the rest are defaults unless the user objects.
  - A factory keeps delivered input in stock, and its crew works it off over the day's production runs. A full crew
    works off a quarter more than its recent deliveries, so the stock shrinks on good days, and a factory nobody feeds
    keeps its base crew's speed. Recent deliveries are an average over peep days.
  - Main input: a factory works its other inputs only while its main input is in stock. Our set lists the main input first and marks the types that run on any one input with the badge peeps/any_input. Vanilla factories with several inputs run on any one.
  - The warehouse holds 8 peep days of recent deliveries (user), at least what the base crew works off in that time.
  - The intake: once a peep day a factory closes its intake to a cargo when the next day's deliveries will not fit, and
    opens it again at half full. The stations near it update their acceptance at once, since the game throws away cargo
    unloaded at a station whose industries refuse it. The vanilla acceptance news comes with each change. A vehicle that
    keeps its load never shows the factory what it brought, so a day the intake stays closed throughout leaves the recent
    average and the jobs unchanged.
  - A delivery that takes a stock past 49,152, three quarters of the 16 bits a stock fits in, closes the intake at once
    (2026-10-07). At day length 28 with cargo scaled by it, a peep day brings about 7 vanilla months of freight. A big
    factory's room left cannot hold that, and the game throws away what does not fit, unpaid. A day the intake closed
    partway still counts its deliveries.
  - Refrigerated cargo and livestock spoil by age. Each peep day's delivery is kept apart, the crew works off the oldest
    first, and what passes 3 peep days is thrown out (user). A full crew loses none once its pace has caught up with the
    deliveries. A newly served abattoir loses about a tenth of its first 3 days' livestock while its pace climbs. A
    perishable stock never grows to the warehouse, so its intake never closes, and an understaffed crew lets the rest
    spoil. A perishable input that waits for its main input will be taken and spoil, but neither our set nor vanilla has
    one.
  - Jobs follow the production rate and the recent deliveries on one curve: full rate up to 64 jobs, past that 4 times
    the input needs twice the extra workers (user). A factory fed by 4 coal mines has 146 jobs, the biggest mine 297.
    While an input waits for its main input behind a closed intake, its share of the jobs fades anyway, since the main input
    may never come back.
  - Output keeps the part of a unit each production run leaves over, so ratios like a refinery's 0.25 chemicals lose nothing. Rounding each run down lost 2.5% at the user's settings, and at day length 1 a small factory's quarter-ratio output would never come.
  - The Requires lines show the stock against the warehouse (user, REDESIGN.md Industry window).
  - Industries from sets that run their own production callbacks keep their own stock and take no part. So does an industry that takes passengers as an input, since its tiles take workers whatever its intake.
  - An intake that closes while its factory waits for its main input gets a warning (user, 2026-10-07, built 2026-10-08,
    commit 45df7a3), since the line feeding it then shuttles its load. The rule stays. The reason joins the vanilla
    acceptance news the intake already sends, in brackets (user, 2026-10-08), as in "Dardston Steelworks no longer
    accepts: Coal (the Steel Mill waits for Iron Ore)".
    - The reason joins when opening the intakes of factories waiting for their main input would bring the cargo back and
      opening every other intake would not. An intake closed on a full stock opens by itself, so it keeps the plain item, even
      beside a waiting factory. A taker that closes beside a waiting factory gets the reason, since then only the main
      input brings the cargo back. Waiting means the main input is out of stock, as on the industry window's Requires
      line that says the others wait for it. The item names the type of the nearest waiting factory and its main input.
      Cargos without the reason, or waiting on another type of factory, come as separate items in the same update. The
      text wraps to a third line in the small news window, which grows to fit.
    - As in vanilla, only the station owner's client gets the item, so each company serving the factory gets one for its own station. Working out the reason only reads game state: one catchment scan, like vanilla's coverage text when placing a station.
    - Tested on the 4-AI save with our sets at day length 28. A new company flying coal to a steel mill got the plain
      item when its coal intake closed past the warehouse cap with ore in stock, and the reason when the mill was out of
      ore, both from a delivery past the cap and from the daily check. A mill fed coal by an AI line, out of ore, got
      the reason from the daily check. A main input's own intake, iron ore, gets the plain item. Intakes that opened again
      sent the plain "now accepts". An airport covering a power station and a steel mill out of ore kept taking coal
      while either intake was open, and lost it with the plain item when the mill's intake closed while the power station's
      was closed full.
    - A dedicated server and a client that joined the company flying the coal stayed identical through 9 months at day length 2, while only the client sent the news: the reason twice, "now accepts" once, and a plain item when the mill closed. Every intake on the map closed in month 8.
    - Built first with a comma, which blurred where the list ends when several cargos share one item. The brackets keep
      it apart: "no longer accepts: Glass, Steel (the Furniture Factory waits for Wood)" (user, 2026-10-08, built in
      jgrpp c04c197). On the 4-AI save, a furniture factory out of wood sent that item from the daily check and one for
      Textiles from an intake closed by hand, each 3 lines in the small news window.
  - Built 2026-10-07 (commits 41ed868 and 389f896). A power station, coal in and nothing out, now keeps its coal in stock too and refuses it when its crew falls behind. With cargo scaled by day length, the base crew's pace is large, so an intake rarely closes on a small route.
  - Measured on the 4-AI save over 6 months at day length 28 against the build before, side by side: a game tick takes
    0.64 ms against 0.66, and peeps 32.2 us against 32.9. 338 factories keep stock. At each month's start they hold 2k
    to 5k units of 33k warehouse room with 1 to 29 intakes closed. Over the 6 months intakes closed 33 times and 164 units
    spoiled. Jobs at industries come to 15.5k against 14.7k, with 3.2k held. Work rides get there 92% of the time
    against 93%. No cargo was thrown away at a station for want of a taker.
  - Tested on the seed 42 map with console deliveries. A steel mill fed only coal makes nothing and its line says others
    wait for ore. Its coal intake closes and opens again at half. A station by it stops and starts accepting coal in step with the
    intake. Milk and livestock spoil after 3 peep days. A refinery fed 400 oil a month made exactly as much petrol and
    chemicals as it worked off. 60,000 ore delivered in one go closed the intake on that delivery.
  - A save from before stocks loads with a stock at every factory, a save with them loads unchanged, and peeps_check
    stayed clean in every run. A dedicated server and a client that joined it stayed identical through 7 months on the
    4-AI save at day length 4. They did again through 6 months from a save with 29 intakes closed, all of which opened
    during the run.
- Cargodist share slice (agreed and built 2026-10-07, commit 530b651). The user picked the bend, the rest are defaults unless the user objects.
  - A factory asks the freight planner for a share of each input from how full its stock is: twice an even share with
    the stock empty, an even share half full, falling in a straight line to an eighth when full (user). Shares only
    count against each other, so while every taker's stock is empty the split stays as before. A perishable stock counts
    as full at its 3-day shelf life, since it spoils before its intake would close, so an understaffed abattoir asks for
    less livestock.
  - A station asks for what the industry its deliveries go to wants: the nearest one that takes the cargo, or with balanced delivery the mean of them all. A station where only houses, or industries without a stock, take the cargo asks for an even share.
  - The planner job reads the wants when it starts and saves them with the job, so a client that joins during a plan
    computes the same plan. Every distribution mode bends. Asymmetric scales each taker's part, nearest lets a filling
    nearest taker have only part of the supply before the next nearest, equal splits the supply by want, and symmetric
    weighs a taker's want both ways.
  - Freight that its destination refuses, on arrival or when the intake closes during unloading, loses its destination
    there. It takes a route passing through to a station that takes the cargo now, or stays aboard, is delivered at the
    first stop that takes it, and back at its pickup station takes a new destination from the plan. Freight that a
    broken route sent back to its pickup gets off there as before. Unload and transfer orders still put refused freight
    off at the station, now as cargo any vehicle can load.
  - Unload orders (user, 2026-10-07, built 2026-10-08, commit db29324): freight a closed intake refuses on an unload order
    follows a plain delivery's rule. It is put off to transfer only when the plan routes it on from that station, else
    it stays aboard, so it is delivered once the intake opens or finds another taker. Transfer orders still put it off.
    Dropped at the station it was lost to the station rating, about 3,100 units of coal over 6 months on the 4-AI save,
    and freight left there never reaches the factory when the intake opens again. Nothing spoils aboard or at a station,
    and a perishable intake closes only past 49,152 in one delivery.
    - The rule holds only where closed intakes alone keep the station from taking the cargo: a scan of its catchment with
      every intake counted open finds the cargo taken. A feeder, which would not take the cargo with every intake open, and
      a station whose taker went for another reason, such as a closure, keep the vanilla unload. The tiles of a taker with a closed intake
      can fall short of what a station needs, since a vanilla power station takes coal on one tile of four, so only the
      scan tells a feeder apart.
    - As on a plain order, a route on that leaves with this vehicle keeps the freight aboard, and only a route on by
      another vehicle puts it off. Unload and leave empty leaves with the refused freight aboard. An intake that closes
      while a vehicle unloads keeps the rest aboard as on a plain order, and that freight looks for a route at the next
      stop.
    - Measured on the 4-AI save with our sets over 6 months at day length 28, freight on asymmetric, against the build
      before, side by side: refused freight put off went from 7.2k units to none, freight station ratings took while it
      waited away from its pickup from 7.7k to 3.8k, and undirected freight left away from its pickup at the end from
      4.5k to 1.2k. Freight delivered at its destination rose 2%, to 583k. Refusals that kept freight aboard count 46k,
      counted at each arrival, since AI lines shuttle a refused load to the factory and back until it opens. A run took 240
      s against 237, peeps 75.9 us a tick against 75.7, and company values stayed within 1%.
    - On the vanilla 4-AI save the same way: put off went from 2.9k to none, freight left loose at stations at the end
      from 2.8k, the share slice's 3,100 units, to 109, and ratings took 49 units against 154. Run time 319 s against
      312. Peep cost matched through month 4 and then rose with the AI games drifting apart, since the loading code runs
      outside the peep timer.
    - Tested with grain planes on the 4-AI save with our sets, the farm's airport handed 4,000 grain a month, and the
      factory's intake closed full for 2 months. On unload and leave empty orders through two factories, the build before
      left 2.5k to 3.3k grain at the first one's airport, and the second got none. Now none was left, the refused grain
      rode its planned route on to the second, which took 390 a day while the first was shut, and the first took 390 a
      day again once it opened. On unload orders that also load, under asymmetric and manual distribution, the build
      before put the grain off and the same plane loaded it again. Now it stayed aboard, the planes flew full between
      farm and intake while it was closed, and the factory took 390 a day once it opened. Transfer orders put it off as
      before.
    - A dedicated server and a client that joined it stayed identical through 8 months at day length 2, with every factory intake on the map, 554, closed in months 2 and 5 while the AIs' loaded vehicles were on their way. The server counted 17k units kept aboard and none put off.
  - New cargo, and cargo looking for a route at a station, only draw takers that accept the cargo now, so once an intake
    shuts nothing new sets off for it, even before the next plan. Freight waiting at the station it was bound for, where
    it can never be delivered, waits for any vehicle when no route on is found.
  - Tested with coal planes on the 4-AI save, from a mine to a power station and on to a second one, 27 and 38 tiles
    away. With both stocks near empty the plan sent 57% to the nearer one. Holding its stock at three quarters cut that
    to 33%, holding it full to 27%, and once its intake closed the plan sent everything to the far one. 44 units bound for
    the nearer one arrived there after its intake closed, took the route on to the far one and stayed aboard.
  - On the 4-AI save over 6 months at day length 28 with freight on asymmetric, against the build before: nothing waited
    at a station that had refused it while still bound there, where the build before left 1,491 units by month 6. AI
    vehicles mostly use unload orders, so in both builds most refused coal is put off at the station, about 3,100 units
    waiting at the end. Peep cost and run time were no higher (255 s against 262), and peeps_check stayed clean.
  - A dedicated server and a client that joined it stayed identical through 4 months at day length 4, from a save 6 months in with intakes closed and plans in flight.

## Checkpoint: industry workers

industry workers (agreed, DESIGN.md Industry workers stage 6). Built 2026-10-06: the workers slice, with the industry
window line (commits 662b1f2 and 9931fdc). Built 2026-10-07: the stock and intake slice, with the stock lines in the
industry window (commits 41ed868 and 389f896, DESIGN.md Industry workers, Stock and intake slice), then the cargodist
share with refused loads finding another taker (commit 530b651, Cargodist share slice). Built 2026-10-08: unload orders
keep freight a closed intake refuses aboard unless the plan routes it on (commit db29324), then the acceptance news names
the main input a factory waits for when its intake closes (commit 45df7a3). Employment from the
town's side shows in the destination view (user, 2026-11-19, [../ui/missed-rides.md](../ui/missed-rides.md)). Night crews at round-the-clock industries are picked in
[industry-shifts.md](industry-shifts.md).
