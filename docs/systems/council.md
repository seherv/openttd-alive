# Council: current rules

The town council: budget, wishes and rules, rivalry between companies, sponsor sites, the old centre and demolition
costs. The decision pages at the end give the reasons and lose to this page where they disagree. Character and patience are in `town-life.md`.

All amounts are base money before inflation, a month is one calendar month, and a peep day is 43,200 ticks.

## The council and its budget
- Every town from 300 residents has a council. It holds at most 1 item under 500 residents, 2 under 2,000, 3 under
  5,000 and 4 from 5,000. A town under 300 loses its council, items and rests.
- It reviews once a month: budget, each item's figure, pay and fees, items that end, then at most one new item.
- Budget a month: residents times 3, times the character, times 60% to 100% by the share of the town's wanted rides
  that were met. Character per resident in tenths: trade 15, resort 12, port 10, works 10, university 7, country 6.
- Each kind takes a fixed share, its allotment: train 30%, waits 25%, workers 20%, trucks 15%, stopping trains 15%,
  stop 10%, quiet nights 10%, barriers 10%, clean centre 10%. What no company earns is paid to no one.
- A per rider item divides its allotment by the riders wanted. The rate is at most 8 a rider (user, 2026-11-17).
- Pay and fees book per company at the review in the finance row "Council Payments".
- The next item is the kind with the highest urgency, its score (0 to 1) times the character weight, from 0.25. A kind
  the town holds is skipped. A want the council gave up rests 12 reviews in that town (same kind and subject).
- Nothing is refused over a company's rating (user, 2026-11-16). The rating only steers which company peeps choose
  and where the town grows.
- Windows: `../ui/council-window.md`.
- Code: `docs/peeps-council.md` Data, Review

### Character weights (tenths, never means no raise)
| | train | waits | stop | workers | trucks | nights | barriers | stopping | clean |
|---|---|---|---|---|---|---|---|---|---|
| country | 10 | 5 | 5 | 10 | never | 15 | 10 | 20 | 5 |
| trade | 20 | 15 | 10 | 5 | 15 | 10 | 15 | 5 | 15 |
| port | 10 | 10 | 10 | 15 | never | never | 10 | 10 | 5 |
| works | 5 | 10 | 10 | 20 | 5 | 5 | 5 | 10 | 5 |
| resort | 15 | 10 | 10 | 5 | 20 | 20 | 10 | 15 | 20 |
| university | 15 | 20 | 15 | 5 | 10 | 5 | 10 | 15 | 15 |

## Wishes (paid per rider or by the month)
- A train to a named city. Raised from 500 residents for the town of at least 1,500 residents and 24 tiles away that
  missed rides name most. Score: those missed rides a day over 2% of the residents. Wanted riders: the larger of the
  missed rides a day and 2% of the residents, times the month's peep days, at least 50. A rider leaves a train at a
  station of one town having started the trip at one of the other, either way, any company, the two stations at least
  half as far apart as the centres. Pays the rate per rider. Met from half the wanted riders. Ends 12 months after
  the first met month, or is withdrawn after 6 unmet months with a score under 0.1. Map: a line between the centres.
- Shorter waits. Raised when the town's typical wait is over 1.25 times its patience with at least 30 boardings a
  peep day. Pays each company the allotment times its share of the boardings, in full while its own wait is inside the
  patience and falling in a line to nothing at twice it. Never ends, no fee, no map mark.
- A stop in a quarter. The town is cut into 8 by 8 tile cells from its centre. The target is the cell with the most
  residents in homes no stop reaches on foot, from 60 residents or 5% of the town, never a met cell. Score: those
  residents over 10% of the town. Met when 70% of the cell's residents are reached by a stop with a boarding that
  month. Pays the allotment, split by boardings at stops that reach the cell, in met months only. A stop counts by its
  walk zone, whatever town it is filed under (user, 2026-11-17). Map: the cell's dashed outline.
- Workers to an industry. Raised for an industry short of transport (no station or no line) with at least 10 open
  jobs. Score: open jobs over 5% of the residents. Wanted riders: open jobs times the month's peep days. A rider is a
  peep on a work ride arriving by vehicle, for the company of its last vehicle. Pays the rate per rider. Met when the
  shortage is gone and riders came. Map: a ring round the industry.
- A stop or workers item ends 12 months after its first met month, or after 12 unmet months in a row (user,
  2026-11-17). A workers item also ends when its industry closes.
- Code: `docs/peeps-council.md` Hooks

## Rules (pay while kept, fee while broken)
A rule never ends (except stopping trains), is never tendered and can be lobbied. Fees have no cap. At twice the
limit they equal the allotment. A rule stays when the town shrinks below its raise size.

| | raised from (residents) | limit |
|---|---|---|
| trucks | 2,000 | 8 a day plus 2 per 1,000 residents |
| quiet nights | 1,000 | 2 a night plus 1 per 5,000 |
| barriers | 1,000 | 15 min an hour at each crossing |
| stopping trains | 300 to 1,999 | 4 stops a day plus 1 per 250 |
| clean centre | 10,000, a battery bus on sale | 2 diesel buses a day plus 1 per 5,000 |

- The limit is set when the rule is raised. The score is the figure over the limit, so a rule is raised from a quarter
  of it.
- Trucks off the old centre. A truck is a road vehicle with freight whose front enters the old centre from outside,
  counted per company in every town with one. Buses, trams, company vans, mail and passengers do not
  count. Kept pays the allotment split by each company's freight delivered to the town. Broken: each
  truck over the limit costs the allotment over a month of trucks at the limit, split by trucks.
- Quiet nights. Night is 23:00 to 6:00 by the peep clock. A night event is a landing at an airport the town hears
  (helicopters too) or a freight train whose front enters the town's near homes tiles from outside. Mail trains count as freight. Kept pays
  the allotment split by day events. Broken: each night event over the limit costs the allotment over a month of nights at the limit, split by night events.
- Barriers. A crossing counts when its tile is near homes. The figure is the worst crossing's barred minutes an hour. Kept pays the allotment split by each
  company's passenger train stops. Broken: each barred minute over the limit costs the allotment over a month of minutes at the limit, charged
  to that crossing's rail owner. A month with no crossing pays nothing and reads kept (user, 2026-12-03).
- Stopping trains. A pass is a passenger train whose front enters the near homes tiles from outside. A stop is a
  passenger train that starts loading at a station whose walk zone reaches the town's homes or centre. Raised at 4
  passes a day. Wanted stops: 4 a day plus 1 per 250 residents, at most the passes a day. Kept (at or over
  wanted) pays the allotment split by stops. Broken: fees are the allotment times the stops short over the wanted,
  split by each company's passes without a stop. Ends after 12 months in a row with no pass, even while held.
- Clean centre. Counted in bus days: one bus seen in the old centre on one peep day. A diesel bus is a company road
  vehicle with passengers that is not a battery bus, the coach included. A battery bus or tram is clean. Counted from
  9,000 residents or while the town holds the rule. Kept (diesel bus days at or under the limit times the
  month's closed days) pays the allotment split by clean bus days. Broken: each diesel bus day over the limit costs the
  allotment over the month's bus days at the limit, split by diesel bus days. A month that closes no peep day gives
  no verdict. A battery bus must be on sale for a raise or a lobby.
- Near homes: a tile with a house tile within 2 tiles, the town of the nearest house. A train counts when it enters
  from a tile that is not near homes.
- Map: hover rings the airports heard, the crossings or the stations reaching the town. Trucks and clean centre show
  the old centre's dashed outline, also while a road tool, tram toolbar or road vehicle's orders are open.
- Code: `docs/peeps-council.md` Rules, Clean old centre

## The old centre
- A saved zone round the town centre, given to a town from 1,000 residents. It is 7 by 7 tiles, or 9 by 9 when the town
  has 5,000 residents at that moment. Never moved or resized.
- Clearing a house with any tile in it costs 4 times the house's clearing cost plus the land. It binds every town and
  pays no one. Land information says so. The town's own clearing, the editor and world generation pay as before.
- While a town holds the trucks rule, roads entering the old centre carry the no goods vehicles sign (drawn only, see
  [first wishes](../design/council-first-wishes.md)). Cobbled streets mark the edge and the hover outline is the
  second marker (user, 2026-11-16, [cobbles](../design/old-centre-cobbles.md)).
- Code: `docs/peeps-council.md` Windows

## Rivalry
PeepsAI companies never bid, lobby or sponsor.
- Tender, on a wish (train, waits, stop or workers, never a rule or a co-funded workers item). A company opens it with
  the first bid, in a town from 2,000 residents. The wish must not be in tender, held or in a bonus year. A bid is in
  the wish's own unit. The first is at most the council's pay now. Each later bid is at most 95% of the lowest and
  never under 10% of the council's pay now. The lowest bidder cannot bid again until undercut. Bids are open.
- The tender closes 30 days after the first bid. The lowest bidder holds the wish for 36 months, and only the holder
  is paid. Waits pay the bid, falling to nothing at twice the patience. A stop pays the bid in a met month with a holder
  boarding. Train and workers pay the bid rate per holder rider up to the wanted riders. Others run there unpaid.
- A held wish does not end by age or unmet months. It ends early when its subject goes or the holder goes bankrupt
  or is bought, with no bonus year.
- Takeover. A holder earning under half of full pay is short that month. Three short reviews in a row lose the wish.
  For 12 months every company but the former holder earns a quarter more from it, and no tender opens on it.
- Lobby. A company pays 6 months of the rule's allotment at this month's budget to raise one of the five rules now,
  in a slot past the town's count. The character must allow it, the town must meet the rule's size, none held, none
  lobbied in the town in the last 12 months, and the town must not hold more items than its count (user, 2026-12-03).
  The company is never named. The usual news line shows.
- Sponsor. A company pays for a site, and its rating aim in that town rises 100 points for 60 reviews (only with a
  station there). One running sponsorship a company and town. A gone company loses its records, no successor takes one.
  - A sports field costs 40,000, allotments 15,000, laid at once, with no room meaning no charge. Land information
    reads "Paid for by <company>" while the company lasts.
- Code: `docs/peeps-council.md` Rivalry

## Sponsor sites
Both join the Sponsor dropdown. A refused command charges nothing.
- District by your station. Town from 1,000 residents, no district running there, a town that grows now. The station
  has a passenger stop and its site passes the satellite check (at least 16 tiles from the centre, nearest to this town,
  12 tiles from other satellites). Costs 80,000, half for the lift and half for homes. The town plants a satellite
  with a target of 12 homes and grows it in 1 of 2 steps instead of 1 of 4. It gives up after 32 idle steps. At the
  12th review, or at once when the station changes owner or goes, it pays back a twelfth of the homes part for each
  home short. The lift part is never paid back. The block is 9 by 9.
- Co-funded industry. Town from 2,000 residents, none co-funded there in 60 reviews. The company names a
  fundable type with a site near the town, which the town picks. The council pays half the fund price of the small
  size, at most 6 months of its budget, and the company the rest. It raises a workers wish for it at once, past the
  town's count, closed to tenders, paying every company's riders. If the game closes the industry early the company
  is paid back its paid sum times the reviews left over 60. Removal by a company, a cheat or the editor refunds
  nothing.
- A merger hands each record to the successor, or refunds it where the successor has one in that town. A bankruptcy
  with no buyer loses the record with no payment.
- Money rule: no printer and no black hole (user, 2026-11-19). A refund never exceeds what was paid. Council money
  comes only from residents and goes out only as item pay for service.
- Code: `docs/peeps-council.md` Rivalry

## Demolition and displaced residents
- Demolition is a cost, never a refusal (user, 2026-10-29). A house costs by its value, trees and open land little.
- Still refused for every company: a house whose set gives it a removal rating over the maximum, an inner road piece
  without extra dynamite, and the airport count and noise limits. A protected house such as the resort hotel is
  refused to an AI, a town or a script but not to a human.
- Residents of a cleared home move into container homes on free land at the town's edge (user, 2026-11-13). A
  container tile holds 16 people. With no land they leave the map.
- A town with containers grows 4 times as fast and fills new homes from containers first. After 30 peep days a
  container comes down and its residents leave.
- The clearing company loses 2,000 rating points over the town's residents (at least 200) per displaced person. It
  goes back as they are rehoused. Those who leave turn it into stranding debt, which fades.
- Code: `docs/peeps-towns.md` for houses and moving.

## Open
- Every number with no user date is a default to tune by play, the district price of 80,000 too. See
  [first wishes](../design/council-first-wishes.md) and [sponsor sites](../design/council-sponsor-sites.md).

## Decisions
- [Local authority](../design/local-authority.md): demolition as a cost, deals instead of blocks, displaced residents.
- [Council wishes and rules](../design/council-wishes.md): what a council asks, pays and charges.
- [Council, the first wishes](../design/council-first-wishes.md): the first 5 items, the budget, the truck sign.
- [Council rules](../design/council-rules.md): quiet nights, barriers and stopping trains, and the near homes tiles.
- [Clean old centre](../design/council-clean-centre.md): the rule on diesel buses in the old centre, in bus days.
- [Council rivalry](../design/council-rivalry.md): tender, takeover, lobby and sponsor. Read before changing who a
  council pays.
- [Council sponsor sites](../design/council-sponsor-sites.md): district and co-funded industry, the money check. Read
  before pricing a sponsor site.
- [Council sponsor sites, as built](../design/council-sponsor-built.md): built steps and measured money cases. Read
  before testing a sponsor site.
