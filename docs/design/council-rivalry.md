# Council rivalry (build spec, 2026-11-17)

Current rules: [Council](../systems/council.md). This page records how they were decided.

Tender, takeover, lobby and sponsor, picked by the user on 2026-11-16 ([council-wishes.md](council-wishes.md)
Rivalry). On 2026-11-17 the user took every default below and the four picks ("all your picks for the rivalry are
good"): a company calls a tender, bids are open, a lobbied rule never names its company, and the windows follow
direction C of [../ui/council-rivalry.md](../ui/council-rivalry.md). The items and their pay are on
[council-first-wishes.md](council-first-wishes.md). Every number is my default, to tune by playing.

PeepsAI companies never bid, lobby or sponsor. They are traffic only, and no script call is added.

## Tender

- A company opens a tender by placing the first bid on a wish (train, waits, stop or workers, never a rule) of a town
  from 2,000 residents. The wish must not be in tender, held, or inside a takeover's bonus year.
- A bid is in the unit the wish pays in: a sum a month for waits and a stop, a rate a rider for a train and workers.
  The first bid is at most what the council pays now (the allotment, or the rate shown). Each later bid is at most
  95% of the lowest, and never under 10% of what the council pays now. The company holding the lowest bid cannot bid
  again until it is undercut.
- Bids are open: every company sees each bid, its company and its date.
- The tender closes 30 days after the first bid. The lowest bidder then holds the wish for 36 months.
- While held, the council pays only the holder:
  - Waits: the bid, in full while the holder's own wait is inside the patience, falling in a straight line to nothing
    at twice the patience. The holder's share of the boardings no longer counts.
  - A stop: the bid in a month the wish is met and the holder had a boarding at a stop reaching the cell.
  - A train and workers: the bid rate for each of the holder's riders, up to the wanted riders.
- The other companies may still run there, unpaid. What the council saves is not carried over.
- A held wish does not end by age and is not given up for unmet months. When the hold ends, the usual rules run
  again from that month, and a wish whose end had come ends then.
- A hold ends early when the wish ends for another reason (its industry closes, the town loses its council) or the
  holder goes bankrupt or is bought. A company that goes loses its bids too.

## Takeover

- A holder is short in a month it earns under half of full pay: half the bid for waits and a stop, half the bid rate
  times the wanted riders for a train and workers.
- Short 3 reviews in a row, the holder loses the wish. It is open to every company again at the council's own pay.
- For the next 12 months every company but the former holder earns a quarter more from it, and no tender can be
  opened on it.

## Lobby

- A company pays the council to raise a rule now. The rule must be one the town's character allows, the town must
  meet the rule's own size conditions and not hold it already, and no company may have lobbied that town in the last
  12 months.
- A town holding more items than its count is not lobbied again (user, 2026-12-03), so it holds one rule past its
  count at a time and never pays out more than its budget. A co-funded workers item is not counted.
- Price: 6 months of the rule's allotment at this month's budget, paid at once through Council Payments.
- The rule is raised with its usual figures, in a slot beyond the town's usual count. The council raises nothing new
  while it holds more than its count.
- The company is never named, in the news or in a window. The news is the usual line for a raised item.
- Five rules can be lobbied, each within its town size: trucks off the old centre, the clean old centre, quiet
  nights, barriers and stopping trains ([council-rules.md](council-rules.md)).

## Sponsor

- A company pays for a site the town then lays at once with its own zone code: a sports field (€40,000) or
  allotments (€15,000), prices following inflation. With no room for the site the command fails and nothing is paid.
  A park square joins once it has art.
- The site's land information reads "Paid for by <company>".
- The town's rating of that company aims 100 points higher for 60 months, shown as its own cause line in the council
  window's ratings. Through the liked company order that moves the company's stops a tile closer in a resident's
  choice between two companies.
- One running sponsorship a company and town. When the company goes, the record goes and the site stays.
- A district by a station and a co-funded industry join as sites, with refunds, on
  [council-sponsor-sites.md](council-sponsor-sites.md).

## News (kind Councils)

- A tender opened, naming the company, the wish and the town. A tender won, naming the winner and its bid.
- A wish taken from its holder.
- A site paid for, naming the company and the town.

## Build order

- Step 1, no windows: tender, takeover and lobby, saved in `PEEP` at v91, their commands, news and test commands.
  Checked on the standing save by the console and a sync test.
- Step 2, no windows: sponsor, saved at v92, with its land information line.
- Step 3: the windows of direction C. Checked by screenshots.

## Built (step 1, jgrpp a4adf8ada9)

Tender, takeover and lobby are built with no windows, saved at v91, and reached only by `peeps_council` until step 3. Code rules are in
[../peeps-council.md](../peeps-council.md) Rivalry.

- The bonus year shields the wish: a takeover hands it back to the usual rules, so a met wish whose 12 met months
  ran out during the hold would end at once and the bonus year could never happen. Through the bonus year the wish
  ends neither by age nor by unmet months, and its usual end runs again at the review after the year. A gone named
  town or a closed industry still ends it at once.
- A wish in tender is shielded the same way for its 30 days, so the companies bid on a wish that stays.
- The 10% floor holds for the first bid too. When 95% of the lowest bid falls under the floor, no bid fits and the
  bid is refused with its own error.
- The review in which a tender closed never counts as short, since the holder had only part of that month.
- A held waits wish pays nothing to a holder with no pickups of its own that month.
- The hold, the short run, the bonus year and the lobby rest count the town's monthly reviews, not days.
- A rate a rider is bid in hundredths of base money. The held bid stays as won for the 36 months and does not follow
  inflation.
- A company that goes, bought or not, loses its bids, and its hold ends with no bonus year. A successor takes neither.
  When the former holder of a bonus year goes, the bonus runs on for every company. When every bid of a tender goes,
  the tender is cancelled.
- A tender on a wish of a town that shrank under 2,000 residents runs to its close, since only the first bid needs
  the residents.
- A lobbied rule counts toward the town's items, so a town under its count raises fewer wishes of its own while it
  holds the rule. Only a full town gets the rule beyond its count.
- Each refusal has its own error: the town holds no such wish, a rule, a small town, held (naming the holder), the
  bonus year (with its months left), the lowest bidder, a wish the council pays nothing for now, above pay, above
  95%, under a tenth and no room. A lobby's are not a rule, the character, a small town, a rule past the count
  already, lobbied recently (with its months left) and held already, in that order, so a rule lobbied this year
  reads as recent, and a town past its count never tells a company to wait.

## Built (step 2, jgrpp b0f2e77dfd)

Sponsor is built with no windows, saved at v92, and reached only by `peeps_council sponsor` until step 3. Code rules
are in [../peeps-council.md](../peeps-council.md) Rivalry.

- A sponsored site is extra: it is not one of the town's zone steps and names no district. The field is the town's
  2x2 pitch site, the allotments the biggest of 6, 5 or 4 plots that fits. A town whose quarter set lacks the
  houses has no room.
- The price is €40,000 or €15,000 in base money times inflation, booked once as Council payments.
- The 60 months count the town's monthly reviews. They run on in a town that shrank under 300 residents, since the
  lift is the town's rating, not its council's pay.
- The lift raises the aim of a company with active or idle stations in the town. With no station there the rating
  has no aim but where it stands, so a lift there would ratchet it up past the 60 months: it gets none. A
  company that pays before it has a station there gets the lift from its first station, for the months left.
- The record keeps the site's area and outlives its lift, so the site reads "Paid for by <company>" for as long as
  the company lasts, on each tile still in the site's zone as a house or open land. A tile built over or taken by a
  later zone reads as its own. A second site by the same company in the same town waits until the lift ran out,
  refused with the months left. Refusals: a town under 300 residents, a lift still running, no room.
- A gone town drops its records. A company that goes, bought or not, loses its records and the successor takes none.
- The lift shows as a cause line under the company's rating row in the council window, from `CouncilSponsorLift`.

## Built (step 3, jgrpp a5c0e3dcfd)

The windows of direction C: a tender window for each wish, the Pays states, the Tenders toggle, the Lobby and
Sponsor dropdowns and the cause line. What each does is on [../ui/council-rivalry.md](../ui/council-rivalry.md)
Built. No save change.
