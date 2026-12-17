# Council sponsor sites, as built

Current rules: [Council](../systems/council.md). This page records how they were decided.

What each build step of [council-sponsor-sites.md](council-sponsor-sites.md) built and the money cases it was checked
with on the standing save. The rules and the money check live on the spec page.

## Built: step 2, the district (2026-11-19)

- Code: `SponsorDistrict`, `CouncilDistrictRefusal`, `ReviewDistrict`, `StopDistrict` and
  `NoteDistrictSatelliteGone` in `peeps/peep_council.cpp`. The push is `PushedSatellite` and `GrowTownSatellite` in
  `peeps/peep_town.cpp`, and the record is saved from `PEEP_SL_COUNCIL_DISTRICTS` (`XSLFI_PEEPS` 100).
- Growing town route: no standing save town grows, since every town is held in 3 months of play (89 of 91 wait for
  power). Tests lift the holds with `peeps_council grows <town> on`, find stop roads with `band`, build the stop with
  `peeps_motorway try stop` and drive steps with `peeps_grow`, as docs/test-commands.md says.
- Checked by console on the standing save, money read before and after each line:
  - Each refusal, a failed command and a station number past 65535 charge nothing. A second buy in the town, a
    field beside the district and a second company's district are refused.
  - A buy costs €80,000. A district grown to 12 homes is delivered at its next review with no refund, and its
    "Paid for by" and its 100 point lift stay for 60 months.
  - A stop removed after the buy pays back €40,000 at the next review and never again, and the lift keeps running.
    A town forgotten as its deletion does pays back €40,000 at once.
  - A clock run out at 6 of 12 homes pays back €20,000 once. Under inflation a buy cost €80,263, and its refund at
    0 homes was €40,131, the homes money paid.
  - Districts that gave up idle under forced growth at 7, 6 and 11 homes paid back €16,666, €20,000 and €3,333 at
    the next review.
  - A company deleted as at bankruptcy loses its record with no payment, and the town keeps the satellite.
  - At growth rate 0 the town does not grow, and a district is refused with its own text.
- A station changes owner only at a merger or a bankruptcy, which erases the company's record first, so that refund
  case has no path of its own.
- Save and load of a running district gives the same record. Not tested: a merge into the town, since forced growth
  never reached a district before it filled or gave up.

## Built: step 3, the industry (2026-11-19)

- Code: `SponsorIndustry`, `IndustryRefusal`, `CouncilIndustryShare`, `PayIndustryCloseShare` and
  `HandOverSponsorships` in `peeps/peep_council.cpp`, the site search `FindCouncilIndustrySite` and
  `BuildCouncilIndustry` in `industry_cmd.cpp`, the close hook in `OnPeepIndustryRemoved`. The record is saved from
  `PEEP_SL_COUNCIL_INDUSTRIES` (`XSLFI_PEEPS` 102).
- A council site reads a near-town type (bakery, dairy, glass works) as a plains type (default). Worldgen's near-town
  band counts from the centre and the council's ring from the town's edge, so near-town types found no site. The ring
  already keeps the site by the town, which is what the band is for.
- The co-funded workers wish is closed to tenders and pays every company's riders (default), since a bid names its
  item by kind and the spec gives it a workers wish's pay and end.
- Checked by console on the standing save with inflation on, money read before and after each line:
  - Refusals charge nothing: a town of 441 residents, a raw type with raw construction off, a store, type 300, a
    second power station, a second running sponsorship of the company in the town and a second co-funding there
    within 60 reviews.
  - Town 6 (3,053 residents, budget €10,990): a bakery's fund price is €146,484. The council's share is capped at
    €65,940, 6 months of budget, and the company pays €80,544.
  - Town 0 (22,302 residents, budget €44,827): a glass works costs €278,320. The share is half, €139,160, and so
    is the price.
  - A company that bulldozes its own dairy gets nothing back, and the record keeps its lift.
  - A flood of the town 6 bakery with 60 reviews left pays back €80,544, the whole paid, and the record drops to 0
    months.
  - The town 0 glass works closed by the game with 38 reviews left pays back €88,134 (€139,160 × 38 / 60) at
    the month end. The record drops to 0 months, so no later month pays again.
  - Under inflation a bakery's fund price rose to €146,966 and the company paid €73,483. Flooded with 30 reviews
    left, it paid back €36,741, half of what was paid.
  - Company 2 merged into 1. Company 1's money rose by company 2's money less its loan, plus €63,720. That is the
    close share of company 2's dairy in town 5 (€65,918 × 58 / 60), where company 1 ran allotments. Company 2's
    field in town 9 went with no payment, since company 1 held a record there. Its town 12 bakery passed to
    company 1 with 58 months left.
  - A company stopped with no buyer lost its town 17 record with no payment.
  - With infinite money off, a company holding €1,000 is refused a €73,604 bakery and keeps its €1,000. The
    standing save runs with infinite money, so this case needs `setting difficulty.infinite_money 0` first.
- Save and load of the six running and closed records, the rests and the co-funded workers items give the same
  listing.

## Built: step 4, the window (2026-11-19)

- Layout A, one Sponsor list: the field and the allotments, then district rows, then industry rows, each group
  split by a divider. A refused row is left out, an empty group loses its divider, and an empty list greys the
  button with the first refusal as its tooltip. A spectator gets "Only a company can deal with a council".
- District rows: the company's stations that pass `CouncilDistrictRefusal`, nearest first by tiles from the
  district centre to the town centre, as "A district by <station>, N tiles". Industry rows: each type with a site,
  by name, the company's share in the price column. The rows come from the refusal and price functions the command
  runs, so the price shown is the price charged (district €80,000 and bakery €73,242 checked by money).
- Each row stores its area when the list is built. Hover outlines the 9x9 block or the industry site, and the
  tooltip says what the row gives in play: homes by the station, or workers the council pays for.
- A running site's rating cause names no station or industry, so the window keeps its width: "Paid for a
  district, 7 of 12 homes, 10 months left" and "Paid for a new Household Goods Factory, rating lifted for 59 more
  months" both fit at the width of a window with no cause line.
- News: "<company> pays <town> for a district by <station>" and "<company> and <town> pay for a new <type>". The
  co-fund news replaces the stock industry opening news, and AIs and game scripts still get the open event.
  Refunds post "<town>'s district stops short, €40,000 paid back to <company> for 12 homes not built" and
  "<industry> closes early, €72,021 paid back to <company>". A merger clash posts the district one, or
  "<industry>'s co-funding ends at a merger, €285,622 paid back to <company>", paid to the successor. A town
  forgotten by `peeps_council forget` posts the district one. A town is deleted only in the scenario editor or at
  world generation, where no company holds a site. Checked with `merge_companies` and `peeps_council forget`.
- List time, town 0 of the standing save (22,302 residents, 14 rows). The window open and every invalidation build
  only the field, allotments and district rows plus a cheap industry check, `CouncilIndustryTermsRefusal`: every
  industry refusal but the site search. That rebuild takes about 1 ms (0.9 to 1.3 ms, other towns 0.03 to 0.35 ms).
  The industry site search runs only on a click on Sponsor, 32 to 64 ms (other towns 32 to 52 ms), most of it
  the region map build, a whole-map pass any site search needs. Its rows last while the list is open, so hover
  works after an invalidation, and go when it closes. A click that ends with no row shows the refusal as an
  error message, as a failed command does. The button is live when either part can offer a row.
- The list build draws no random (checked by `offers`, both game and peep random kept) and its region scope ends
  with the build.
