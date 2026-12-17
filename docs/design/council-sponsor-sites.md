# Council sponsor sites, a district and an industry (build spec, 2026-11-19)

Current rules: [Council](../systems/council.md). This page records how they were decided.

Two sites a company can sponsor beside the sports field and allotments, from direction C of
[local-authority.md](local-authority.md) Deals revisited (user, 2026-11-19). The sponsor rules they join are on
[council-rivalry.md](council-rivalry.md) Sponsor, the window on [../ui/council-rivalry.md](../ui/council-rivalry.md).
The user's condition: "don't wanna create money printers or money black holes". Every number here is my default, to
tune by playing. PeepsAI never sponsors.

## Facts (jgrpp branch peeps, read 2026-11-19)

Sponsor as built:
- `CmdCouncilSponsor` (`peeps/peep_council.cpp:2537`) checks `SponsorRefusal` (`:2462`), finds the plot with
  `FindSponsoredZone` (`peeps/peep_zone.cpp:1139`) in the test run and lays it with `LaySponsoredZone` (`:1147`) in
  the execute run. With no room it fails and nothing is paid. The price books as `ExpensesType::CouncilPayments`.
- Prices are `COUNCIL_SITE_PRICES` (`peep_council.cpp:2437`), €40,000 and €15,000 times inflation. The money leaves
  the game. No one receives it.
- The record is `CouncilSponsorship` (`peeps/peep_council.h:87`): town, company, site, area, months. The lift is
  `COUNCIL_SPONSOR_LIFT` 100 points (`:77`) for `COUNCIL_SPONSOR_MONTHS` 60 reviews (`:75`), added to the active and
  idle station aims in `PeepRatingAim` (`peeps/peep_mood.cpp:620`). One running sponsorship a company and town.
- "Paid for by" is `STR_LAI_COUNCIL_SPONSORED` (`lang/english.txt:3458`), shown from `CouncilSponsorOn`
  (`peep_council.cpp:2509`) in `GetTileDesc` (`landscape.cpp:547`) for a tile still in the site's zone.
- Saved in `PEEP` from `PEEP_SL_COUNCIL_SPONSORS` 92 (`sl/extended_ver_sl.h:228`). `XSLFI_PEEPS` is at 99 now.

Satellites:
- `TryPlantTownSatellite` (`peeps/peep_town.cpp:493`) runs only from `TownTickHandler` (`town_cmd.cpp:1034`), on a
  step where the town grows. One draw a step. With a liked line (`TownLikedLines`, `:397`, a company rated above Very
  Good with a passenger link out of a station near the town) 2 in 32 steps look at that company's stations first,
  else 1 in 32 looks at the stations of every company's lines, and with none of those at the roads out.
- The spot is `SatelliteStationSites` (`:460`): stations up to 4 links out from the town's stations, each offering the
  nearest growth road within 7 tiles, else the station tile. `IsSatelliteSite` (`:359`) keeps it in the band
  (`GetSatelliteBand`, `:351`, at least 16 tiles from the centre, past walking range), nearest to this town, 4 tiles
  from the map edge and 12 from the town's other satellites. `StartTownSatellite` (`:482`) picks one at random.
- No call starts a satellite at a given tile, and a station with no passenger link is never offered. The new code
  pushes `{centre, 0, 0}` onto `Town::satellites` (`town.h:89`, saved in `sl/town_sl.cpp:362`) after the band check.
- Room: `TownSatelliteRoom` (`:338`), none under 2,000 residents (1,000 for a city), one more each 4,000, at most 4.
- Growth is shared. `GrowTownStreets` (`town_cmd.cpp:2724`) grows a satellite in 1 of 4 steps
  (`GrowsSatelliteThisStep`, `:525`), so a satellite adds no growth to the town and only moves where the town grows.
  `GrowTownSatellite` (`:531`) drops one after 32 steps in a row with no house. A satellite the town reaches merges.
- What stalls homes there: the step only runs when `PeepTownMayGrow` (`peeps/peep_home.cpp:78`) holds, which needs
  the needs share (`PEEP_GROW_NEEDS`), food from the founding size (`:64`), power (`peep_power.cpp:856`), no empty home
  to fill first, and building sites under the cap (`PeepTownSitesFull`, `peep_site.cpp:65`), whose homes wait on
  the builders' yard's wood, steel and glass. Then `GrowTownFrom` (`town_cmd.cpp:2672`) needs a growth road or flat
  land, and every house plot passes the town's keep-outs and street rules.

Council budget:
- `PeepCouncilBudget` (`peep_council.cpp:393`): residents times €3 (`:42`) times the character (`:63`, country 0.6,
  trade 1.5, port 1, works 1, resort 1.2, university 0.7) times 60% to 100% by the met share of wanted rides
  (`BudgetPercent`, `:379`), times inflation.
- The money is made from residents each month. It exists only as each item's pay, booked to companies at the review.
  What no company earns is not carried over and never paid to anyone.
- Allotments (`:44`): train 30%, waits 25%, stop 10%, workers 20%, trucks 15%, nights 10%, barriers 10%, stopping
  trains 15%, clean centre 10%. A town holds at most 4 items, so its biggest four take 90%. A lobbied rule sits beyond
  the count. `ItemWorth` (`:407`) caps a per-rider item at €8 a rider (`:46`).

Industry funding:
- `CmdBuildIndustry` (`industry_cmd.cpp:2331`) charges `GetConstructionCost` (`:3564`): the build price times the
  type's `fund_cost_multiplier` over 256, raw types on the raw price when `raw_industry_construction` is 1. As
  `ExpensesType::Other`, money that leaves the game.
- Multipliers in `industryset/src/industries.pnml:108-139`: power station 15, dairy 45, mixed farm 49, bakery and
  greenhouse 50, arable and cotton farm 55, dairy farm 60, fishing grounds 88, forest, glass works and furniture
  factory 95, abattoir 115, bug farm, textile mill, clothing and household goods factory 120, plastics plant 125,
  pharma lab 170, steel mill 190, refinery 200, sand pit 210, oil wells 230, iron ore mine 232, coal mine 252.
- The region check is `worldgen::IndustryRegionError` (`worldgen/industry_regions.cpp:325`) inside
  `CreateNewIndustryHelper` (`industry_cmd.cpp:2245`, called at `:2268`), by the first cargo made
  (`REGION_RULES`, `:46`). Mines in hills, forests on hillsides, farms on plains, sand pits on low banks, oil wells on
  islands, the refinery on the coast, every factory and food plant on plains near a town.
- The industry's town is the nearest (`FindTownForIndustry`). A funded industry has no owner. `Industry::founder` is
  kept and handed on in a merger (`:1115`).
- Closure (`ChangeIndustryProduction`, `:3240`): in the smooth economy only when a product's rate sits at 1 and the
  monthly draw falls, a processing plant after 5 years without production (`:3366`), or by NewGRF callback. Only the
  last of a type is spared (`:3115`). A newly funded industry has no grace years.

The workers wish:
- `WorkersCandidate` (`peep_council.cpp:820`) raises it for the town's industry short of transport (NoStation or
  NoLine) with at least 10 open jobs. Wanted riders are the open jobs times the month's peep days. One workers item a
  town (`FindItem`), and `CountingItem` (`:1739`) finds it by kind alone.
- A rider is a peep on a work ride arriving by vehicle (`OnPeepCouncilWorkerArrived`, `:1818`), for the company of
  the last vehicle. `ReviewWorkers` (`:1364`) pays the rate, the workers allotment over the wanted riders, capped €8.
- It ends 12 months after its first met month, after 12 unmet months, or when the industry goes
  (`ForgetCouncilIndustry`, `:2050`).

## Money on the standing save

From a 2 month `play_test.sh` on `tools/testbase/standing.sav` (2020-08 and 2020-09, `peeps_info`, `peeps_council
list`), unless marked otherwise.

| figure | value | where from |
|---|---|---|
| residents a home | 14.0 | 219,875 residents in 15,673 homes |
| rides a resident a peep day, whole map | 0.075 | 66,348 boardings over 4.04 peep days, most homes have no stop |
| rides a resident a peep day, served | about 0.5, an estimate | 28% employed riding 2 a workday, plus outings |
| fare a ride | about €4.40 | €290,336 bus fares over 66,348 boardings in the month |
| budget, town of 3,000 | €5,900 to €11,300 a month | Valdecigarras Pueblo 3,271 port, Vega del Pico 3,027 trade |
| budget, town of 20,000 | €71,800 a month | Torresoja 21,558 trade, 46,030 for a 22,237 port town (first wishes) |
| a workers wish's worth | €80 to €400 a month | 29 workers items listed in month 1 |
| fund price, steel mill | €556,640 | `peeps_council fund` at load, no inflation yet |
| fund price, others | glass works, forest €278,320, refinery €585,937, coal mine €738,281 | same line |
| fund price, raw types | not fundable | `raw_industry_construction` 0 on the save |
| coal mine output, 6 months | 27,299 units, €431,883 as one 50 tile trip | busiest coal mine, 6 months of history |
| iron ore mine, sand pit, 6 months | €430,237 and €444,314 at 50 tiles, none carried | busiest of each type |
| steel mill output | none | no mill gets ore or coal on the save |

89 of 91 towns on the save wait for power, so none of them grows. A district sold there today does not grow.
At load, no town of the four biggest passes the needs gate either (needs share 5 to 320 of the 750 needed), and no
company station sits in their satellite bands, so a district test needs a town that grows and a station built for it.

The prices check out. The steel mill's half, €278,320, fits under 6 months of budget from a trade town of about
15,000 residents (Torresoja's €66,100 a month gives €396,500), so the cap binds only in smaller towns, as meant. A
fed plant's cargo pays only by real transport, and an unfed one makes nothing. The district's €80,000 stays: the
field's price for the field's lift plus €40,000 for 12 homes, and no figure here argues against it.

## A district by your station

- The company names one of its stations with a passenger stop (bus, tram, train, ship or air). Its centre is the
  nearest growth road within 7 tiles of the station, else the station tile, and it must pass the town's satellite
  check, in the band, nearest to this town and 12 tiles from its other satellites. No line is needed.
- The band puts a district at least 16 tiles from the centre, past walking range, so direction B's "6 tiles out"
  reads as a halt past the town's edge.
- It needs a town from 1,000 residents, no other company's district running there, no running sponsorship of the
  company in the town (as for every site), a town that grows at all (`TownFlag::IsGrowing`, which a game script
  override, town growth off with no funded buildings or an unmet climate goal clears), and `PeepTownMayGrow` true now.
  A town held back says why in the refusal ("The town waits for power, so no district can grow").
- On payment the town plants a satellite at that centre beyond its room count, with the record's target of 12 homes.
  While the district holds fewer than 12 homes, every satellite step of the town grows it, and the town grows a
  satellite in 1 of 2 steps instead of 1 of 4. No step is added, so while it builds, the district takes homes the
  town otherwise builds elsewhere.
- It gives up after 32 idle steps, as an ordinary satellite does, so a district that cannot build drags the town for
  no more than those steps. It then stops and pays back for its homes short at the next review, and the town's steps
  go back to normal. Until then no new satellite starts within 12 tiles of its centre, since the review finds the
  district's satellite by that tile. Its homes go through every usual growth check, and a stalled town stalls the district.
- Delivered at 12 homes built in the district (the satellite's own `houses` count). A district the town's own
  growth reaches and merges counts as delivered, recorded by the step that merges it. The district then is an ordinary
  satellite and the record keeps only the plaque and the lift.
- The clock runs 12 reviews. A district short of 12 homes at its 12th review stops being pushed and pays back.
- The lift and plaque are the sports field's: 100 points for 60 months, "Paid for by" on the town's homes in the
  district's block, 9x9 round its centre.
- It costs €80,000 times inflation in two parts: €40,000 for the lift, as the field costs, and €40,000 for the homes,
  about two years of the district's fares at good service. Only the homes part is paid back.

## A co-funded industry

- The company names a type it can fund now (`enabled`, the raw industry setting, the availability callback), whose
  region has a site near the town. The town picks the site.
- The town searches tiles in rings out from its edge (its thinning radius plus 2) to 24 tiles beyond, nearest first,
  then by tile index, and takes the first where every layout check of `CreateNewIndustryHelper` passes and
  `FindTownForIndustry` names this town. No luck, so prospecting's chance does not apply.
- It needs a town from 2,000 residents, no co-funding there by any company in the last 60 reviews, and no running
  sponsorship of the company in the town. With no site the command fails and nothing is paid.
- The council covers half the type's fund price, but at most 6 months of its budget this month (the lobby's unit).
  The company pays the rest, so at least half.
- At once the council raises a workers wish for the industry, with wanted riders from its open jobs. Like a lobbied
  rule it takes a slot past the town's usual count. When the town already holds a workers wish for another industry,
  it holds both, and `CountingItem` and `OnPeepCouncilWorkerArrived` find the item by industry. Its pay and end are a
  workers wish's.
- The industry's land information gains a line, "Paid for by <company> and <town>". The lift is the field's.

## The money check

Money is made only where council pay is booked (from residents) and where cargo pays. Money leaves the game in the
sponsor price and the fund price. A refund is made money and never exceeds what was paid.

District flows:
- The company pays €80,000: €40,000 for the lift and €40,000 for the homes. Nobody receives it.
- The town grows, in a new place, the homes it builds anyway. Its residents and budget do not change, so the
  district raises no council money. A town boxed in at its centre gains the homes as new residents, 168 at 14 a home,
  adding €500 to €760 a month of budget at trade 1.5. That budget pays only companies earning items by real service.
- The company's riders from those homes pay fares by real transport.
- The refund is a twelfth of the homes part for each home short of 12, paid at the 12th review. The district stops
  early and pays the same refund at the next review when the station changes owner, the town goes, or the station is
  removed, even by its own company. The lift part is never paid back and the lift runs its 60 months. A company that
  buys a district and removes the station at once has paid what a sports field costs for what it gives.
  The record keeps the base money paid, so inflation never raises a refund past the price.

Company gone, each site:
- At a merger each record passes to the successor, as stations do, lift and refund with it.
- When the successor already runs a sponsorship in that town, the gone company's record goes. A running district
  stops at once and pays its homes refund to the successor. A standing co-funded industry pays its close share to
  the successor. The successor gains what the gone company would have, never more.
- A bankruptcy with no buyer loses the record with no payment. The homes stay as an ordinary satellite, the
  industry as an ordinary industry.

Industry flows:
- The company pays at least half the fund price. Nobody receives it. The council's share is made by no one and paid
  to no one, a discount bounded by 6 months of its budget in 60, a tenth of the town's money over those years.
- Freight and workers pay only by real transport. With no service the industry pays nothing and its workers wish ends
  after 12 unmet months.
- A refund when the game closes the industry before its 60 reviews: the company's paid sum times the reviews left,
  over 60, at the close. An industry removed by a company, a cheat or the scenario editor refunds nothing. A game
  close is the monthly closure or a flood. The refund ends the lift, since it buys back the months left.

Printer, each site:
- Nothing pays back on its own. A district's homes earn only as fares. An industry earns only as cargo carried and
  workers carried.
- Repeats are bounded: one running sponsorship a company and town (60 reviews), one district at a time a town, one
  co-funding a town in 60 reviews. A company can sponsor in every town, but each pays its own price for its own
  service.
- The council money a district can add comes only from residents its town cannot house otherwise, and goes out only
  as item pay for service.

Black hole, each site:
- Nothing is taken when the town cannot deliver now: no room for the site, no site in the region, or a town held
  from growing.
- A district that stalls later pays back its short share at 12 reviews, or at once when its station goes.
- An industry the game closes early pays back the share of the 60 months left.
- A refused or failed command charges nothing, in the test run and the execute run alike.

Worked examples (base money, standing save figures):

- A district by a station of Vega del Pico (3,027 residents) costs €80,000. With good service it earns about
  €17,900 a year in fares (168 residents, 0.5 rides a peep day, 48.5 peep days, €4.40 a ride). With no service it
  earns nothing, and the refund pays back a twelfth of the homes part for each home the town did not build.
- A district in a town waiting for power is refused and costs nothing.
- A steel mill co-funded by Torresoja costs the company half its price, since the council's half fits under its
  €430,700. With good service it earns its cargo (not measured yet) and a workers wish worth up to €400 a month. With
  no service it earns nothing, and the wish ends after 12 unmet months.
- The same mill by Vega del Pico costs the company the price less €67,800, and yields the same.

The district's €80,000 is about 4.5 years of its own fares at good service. That reads right, since good service
earns the same growth free, only slower. The fares overstate what the district adds, since its homes are ones the
town builds anyway, only elsewhere. They are new fares only where no stop of the company would reach those homes.
So €80,000 is a default to tune in play, and the refund covers a district that fails.

## UI defaults

Both join the Sponsor dropdown of the council window as built (`WID_TA_SPONSOR`, `peep_council_gui.cpp:412`). A row
there is one pick that posts its command at once, and a district or an industry needs a second choice. The smallest
change keeps that model with one row for each station and each type, in groups split by the game's dropdown divider
(`MakeDropDownListDividerItem`). No new control.

```
 [Sponsor ▾]
   A sports field                        €40,000
   Allotments                            €15,000
   ──────────────────────────────────────────────
   A district by Prado Halt, 18 tiles    €80,000
   A district by Ribera Cross, 21 tiles  €80,000
   ──────────────────────────────────────────────
   A steel mill                         €278,320
   A glass works                        €139,160
```

- District rows list the company's stations with a passenger stop whose centre passes the satellite check, nearest
  first. Hover outlines the district's first block, 9x9 round its centre, with the site outline's look.
- Industry rows list the types with a site, each with the company's share at the right. Hover outlines the site the
  town takes.
- Each row's tooltip says what it gives in play, "The town builds 12 homes by Prado Halt within a year, and their
  people ride from it" or "Opens by Torresoja, and the council pays for the workers you bring". No payback years.
- A refused row is left out, a group with no row loses its divider, and an empty list greys the button with the
  refusal in its tooltip, as built.
- The rating cause line gains "Paid for a district, 7 of 12 homes, 8 months left". The news names the
  company, the site and the town, and a refund adds "€13,300 paid back for 4 homes not built".

## Save and network

- `CouncilSite` gains District and Industry. `CouncilSponsorship` gains the station, the industry, the satellite
  centre, the base money paid, the target homes and the clock's reviews. `PEEP` from `XSLFI_PEEPS` 100 holds
  the district layout, and 102 adds the industry, each town's co-funding rest and the co-funded workers item's flag.
- The record's area is the district's fixed 9x9 block round its centre, the block the window's hover outlines, so
  "Paid for by" reads on the town's homes there through `CouncilSponsorOn` with a house check in place of the zone
  check.
- The satellite is the town's, saved in its chunk as now. The record finds it by centre tile. The step that drops
  it writes the record's homes: 12 when the town's growth merged it, the homes built when it gave up idle. The next
  review stops the district on that count.
- The game's command list is full (256 in a byte), so both sites go through `CmdCouncilSponsor`, whose new `uint16_t`
  target names the station for a district and the type for an industry.
- Both commands take only the town, the site, the station or type, and a layout seed from the window. The server
  runs the same site search in the test and execute runs. The search walks tiles in a fixed order and draws nothing,
  and the satellite step draws from `Random` where `GrowsSatelliteThisStep` already does.
- Refunds book at the town's review, on server and clients alike, through Council Payments as negative cost.
- Clients read the dropdown rows through the same functions the commands check, so a window never offers what the
  command refuses.

## Build steps

What each step built and how it was checked is on [council-sponsor-built.md](council-sponsor-built.md).

1. Measure with a test line that prints each type's fund price on the standing save and an industry's last year of
   produced and delivered value. Put the figures in Money on the standing save and check the prices against them.
2. The district, no window: the site, the record, the satellite push, the clock and refund, saved, with
   `peeps_council sponsor <town> district <company> <station>`. Checked on a test save where the town grows, by the
   console and a 4 month sync test.
3. The industry, no window: the site search, the split price, the second workers item, the early close refund, with
   `peeps_council sponsor <town> industry <company> <type>`. Checked by the console and a 4 month sync test.
4. The window: the grouped rows, hover outlines, tooltips, the cause line and news. Checked by screenshots.

## Defaults set by the money rule

- The council's half of an industry is capped at 6 months of its budget, so in a small town the company pays more
  than half. Uncapped, any town of 2,000 gives away half a steel mill, about 3 years of its whole budget.
- A district in a town held from growing is refused rather than sold with a refund later. On the standing save 89
  of 91 towns wait for power, so the rows stay out until power runs.
