# Local authority

Current rules: [Council](../systems/council.md). This page records how they were decided.

Raised (user, 2026-10-29): "i don't like the local authority thing. i want demolishing to be more of a cost thing
rather than a local authority thing, its a transportation game and we want to transport people." The user likes the
authority as an idea, not as a block, and wants other uses for it. First thought: deals with companies to fund industries
or give residents jobs.

What exists: each company's rating in a town follows the town's mood and the share of rides that worked
(decided.md Town rating), peeps prefer liked companies, and towns grow toward them. Vanilla's rating limits demolition
and station building, and the window offers advertising, statue, fund buildings, road works, bribe and exclusive rights.

## Decided (user, 2026-10-29)

- The rating never blocks demolition. Demolition costs money by what stands there: little for trees, parks, allotments
  and sheds, more for houses by their value. Open: what a cleared home's residents do, a cost in another coin, never a
  refusal (Displaced residents, below).

## Deals (user, 2026-10-29: all four), each to shape before its build

- Contracts. The town asks for what its needs loop lacks, a line to a neighbour, buses through a district, workers to the
  steel works, and pays a subsidy per rider or per delivery for a year. Reuses the needs and jobs the sim already counts.
- Co-funded industries. Company and town fund an industry together, the town gives land and its residents the jobs.
  Ties the fund industry action to the jobs loop.
- Land deals. The town sells a station patch at a price, or grants it free against a passenger station built within a
  year.
- Planning. Pay the town to lay a main road to a neighbour, or to grow a district toward a station.
- The rating stays what it is today: which company peeps choose and where the town grows. Noise limits (airports) keep
  their check.

### Deals revisited (2026-11-19)

The user no longer remembered the deals and asked to discuss them again. What became of each since the rework:

- Contracts are built as the council wishes (a train to a named town, shorter waits, a stop in a quarter, workers to
  an industry), paid per rider or by the month from the council budget. A tender lets a company hold one at its bid.
- Land deals have nothing left to do. Nothing is refused since the walls came down, and Buy land on a house (the
  corridor deal) already sells town land with no rating loss while the town rehouses the people.
- Planning a main road: a company builds the road itself, and generation lays main roads between towns.
- Planning a district toward a station: satellites already start near a liked line's stops (`TownLikedLines`), but only
  once a line carries riders. A new station in open country never gets one.
- Co-funded industries: a company can already fund an industry inside its region. Co-funding adds only a town-picked
  site and a split price, and the workers wish already pays for its commuters.

Directions:

- A, close the deals. The wishes, tender, sponsor and Buy land cover what they aimed at.
- B, a district by your station as a third sponsor site (my pick). The company pays and names one of its passenger
  stations near the town. Over the next months the town lays a short street block and homes round it through its usual
  growth checks, as a satellite. In play: a halt in a field 6 tiles out, paid for, grows a small district within a
  year, and its homes ride from the day they fill. Priced well above the sports field, because good service earns the
  same growth free, only slower.
- C, B plus a co-funded industry as a fourth sponsor site. The company pays half, the town picks a site near its homes
  inside the type's region, and the council raises a workers wish for it at once.

Decided (user, 2026-11-19): C, "c is very interesting". Money must balance (user): "don't wanna create money
printers or money black holes". The build spec is [council-sponsor-sites.md](council-sponsor-sites.md).

## Displaced residents (user picked B, 2026-11-13)

Today `OnPeepHouseRemoved` frees a cleared home's residents (`MoveOut`), so they leave the map at once and demolition
costs only money. A healthy town has no vacant homes: grey homes stand only while a town sheds for unmet needs, power or
food, and come down after 4 peep days.

- A, leave at once, as today. Demolition is a bill and nothing more.
- B, wait and rehouse (picked): the residents join the town's count of people waiting for a home (saved). The town
  builds homes for them first, faster than its usual growth, through the same sites, builders' yard and needs check. A
  cut through the centre shows as new building sites at the edge, and a town that can't grow can't rehouse anyone. Each
  new home fills from the waiting count first. While people wait, the company that cleared their homes carries a debt
  on its rating there, as the stranding debt works, fading as they move in. Anyone still waiting after about 30 peep
  days leaves the map.
- C, crowd in: they squeeze into homes that stand and the town reads overcrowded until growth catches up. Nothing shows
  on the map.

With B the corridor deal gets its clearing clock (city-transit.md): the town builds the new homes first, then clears
each corridor house as its people move out, with no rating debt, which is what the deal's price buys. Bulldozing stays
fast, with the wait and the debt.

### Where they sleep while they wait (user picked 1, 2026-11-13)

Asked (user): where do the waiting people go at night. B as written kept them as a count, off the map, which reads wrong
once peeps live a day and night.
- 1, temporary homes (picked): the town puts up a block of container homes on free land at its edge, through its
  growth search and keep-outs, and the displaced move in at once, keeping their jobs. Their commutes now start at the
  edge, so a cut through the centre shifts where your riders come from. Each new permanent home takes its residents
  from the containers first, and an empty block comes down. While the blocks stand, the rating debt stands. Their
  residents count as least happy, so a shedding town loses them first. No free land in reach: they leave the map.
  Needs a town-built house type with Gemini art, never sold to players.
- 2, lodge with others: each moves in with a home in the same town over its places, keeps its job, and sleeps there.
  Nothing shows on the map, but the town keeps its riders.

### Built (2026-11-13)

- `peep_displaced.cpp`. A house cleared by a company, or by no one (a disaster), sends its residents to container homes;
  a house the town renews or a container it takes down moves them out as before. Clearing homes for a new building and
  shedding send them to containers too ([moving-house.md](moving-house.md)). The containers go up once
  the clearing command ends (`PeepDisplaceHold`), never on land the same command clears next.
- Container homes: 4 houseset types (ids 52-55), 1x1, probability 0 and kept out of the picker, so only the engine lays
  them. 16 people a tile, near the 18.7 residents an ITL home holds on the standing save, so a cleared home needs about
  a tile. Each holds exactly the residents it went up for, not its type's population.
- Land: beside the town's container block first, the tile with the most containers round it, else the farthest free
  tile by a town road within the outer zone plus 2 (at least 6 from the centre), never in the inner half of that
  reach, through the growth plot checks (`CanTownPlaceContainer`). Bare ground a bulldozer left stays free until it
  grows back to grass, so the clearing player can build there. Residents with no land left leave the map.
- Rehousing: a town with containers grows 4 times as fast (`PEEP_REHOUSE_GROWTH_SPEEDUP`), and each new home fills from
  the containers, longest waiting first, before anyone new moves in. An emptied container comes down.
- Containers shed before other homes, and power shortage takes one down before emptying a home. After 30 peep days a
  container comes down and its residents leave.
- Debt: the clearing company loses 2,000 points over the town's residents (floored at 200) per person, so displacing a
  tenth of a town costs 200, as stranding a tenth for 2 days would. It stands while they wait and goes back as they are
  rehoused. Residents who leave turn their share into stranding debt, which fades. A gone company's debt goes, and a
  merger hands it over as it hands over stranding debt. The town rating and magic bulldozer cheats charge nothing.
- A house placed over another (`place_houses` with replace) clears it as the town does, so its residents move out.
- The owed homes are `PeepWorld::town_containers` (`PeepTownOwedHomes`), the list a corridor deal adds to.

## Rework, round 1 (2026-11-16)

Raised (user, 2026-11-16): "i'm not very happy at the way it works right now. it only stops fun from happening, but
obviously we could make it offer incentives/subsidies or give restrictions that are more fun than 'building not allowed
here'."

### What the council does today (jgrpp peeps, read 2026-11-16)

- Refuses a house or store whose rating figure is over the company's rating (`CheckRemoveTownBuilding`,
  `town_cmd.cpp`), and takes that figure off the rating. The 2026-10-29 decision above was never built, only the
  displaced residents and the corridor were.
- Refuses a new station near a town at Very Poor or worse (`CheckIfAuthorityAllowsNewStation`).
- Refuses removing a town road, bridge or tunnel under a rating threshold (`CheckforTownRating`), and an inner road
  piece without the extra dynamite setting.
- Refuses a third airport in a town, or one over the noise budget with the noise setting on (`station_cmd.cpp`).
- Fines the rating: trees 35, a road piece 18 or 50, a bridge or tunnel 250, a water tile 200.
- Sells the 8 vanilla actions unchanged: 3 advertising sizes, road works, statue, fund buildings, exclusive rights,
  bribe. None reads peeps.
- Vanilla subsidies still run (`SubsidyMonthlyLoop`), random pairs read from vanilla cargo figures.
- Ours: the rating follows the rides and food halves, less stranding and displaced debt. Peeps prefer a liked
  company's stops (`RatingTiles`) and a town looks for satellites by liked lines (`TownLikedLines`).

### Attack

- The council has no wants. It only reacts to damage, so every line above is a no or a fine. The sim already counts
  what each town lacks: missed rides by kind, reason and named town (`misses`), food, power, hotel demand, open jobs.
  A council that speaks for those figures needs no new simulation.
- A subsidy for a ride the fare already pays is free money. The council should buy what fares never cover: the night
  bus, the hamlet line, the clinic run, the worker shuttle. Continental towns buy public transport this way.
- The rating already rewards good service, so a council payment must add what the rating lacks: money, and a named
  target on the map.
- A rule is fun when the player can answer it by building and can see it on the map. A refusal allows neither. "Trucks
  through Market Street pay a fee" makes a bypass worth building.
- Conjured money never runs out. A council budget from its residents makes it choose, and a town served well grows
  and buys more.
- With two players, exclusive rights, bribes and road works are tools against the one friend. Wishes both can earn
  from make a better rivalry.
- A rule checked per vehicle per tick costs frame time. Each rule counts at an event the game already has: a vehicle
  entering a marked road tile, a landing, a station visit.

### Directions for the council's role

Every direction takes the walls down: nothing above is refused, each has a price or a consequence the sim already
gives (stranded walkers, displaced residents, peeps shunning a disliked company).

- A, the council as customer. It lists wishes drawn from the town's missed rides and shortages and pays for each from
  its budget. No rules. The four deals fit: contracts are its wishes, and land, planning and co-funded industries are
  what the company asks of it.
- B, wishes and rules as one thing (my pick). Every council item has three parts: what it wants, what it pays while
  met, what it charges while ignored. "Night buses to the steel works" pays per rider. "Trucks off Market Street" pays
  a monthly sum under 20 trucks a day and charges a fee per truck over it. "Quiet nights at the airport" is the
  airport noise case. No rule exists without a way to earn from it.
- C, B plus a town character. Each town gets a temper at founding (old centre, green, industrial, resort) that picks
  which wishes it raises and how much it pays, so two towns of one size play differently.

### Defaults I take unless the user objects

- The budget is a monthly sum by residents and mood, shown as one line. Wishes are paid from it, most urgent first.
- A ride wish pays per rider to whichever company carries them, with no award step.
- The 8 vanilla actions and vanilla subsidies go. Outstanding already stands in for the statue.
- Build order: walls down, then wishes from missed rides, then rules, each shaped before its build. The council
  window gets its own design pass in `docs/ui/` once the role is picked.

### Decided (user, 2026-11-16)

- C: "c is a great idea, i'd integrate it with the town generation too to pick the character of a town". The
  character also sets the town's tolerance to waiting. Characters and patience on
  [town-character.md](town-character.md), wishes, rules and rivalry on [council-wishes.md](council-wishes.md).
- Bribes and exclusive rights: other ways to work against the friend first, else keep both (council-wishes.md
  Rivalry).

### Built (2026-11-16): walls down

- No company, human or AI, is refused over its rating: houses, stores, a new station, and a town road, bridge or
  tunnel removed or converted. The rating checks are gone, and `town_council_tolerance` now sets only the airport
  noise limit. Its help text says so, and its Permissive choice reads "Permissive (no airport limits)".
- No company pays rating for a house or store it clears, only the removal cost and, for a home with residents, the
  displaced debt. A town footpath, a road piece (18, or 50 inner), a bridge or tunnel (250) and trees keep their fines
  until the rules build replaces them.
- Still refused for every company: a house whose set gives it a removal rating over the maximum, an inner road piece
  without extra dynamite, a slower bridge over a town road, and the airport count and noise limits. A house with the
  set's protected flag, such as the resort hotel, is refused to an AI, a town or a script but not to a human, as in
  vanilla.
- Standing save, town 11 at minimum rating: a home of 30 cost €375 and 20 points of displaced debt, no fine. A store,
  a 2x2 office clicked on a non-north tile (€1,171), road pieces, 9 bridges and, by its price a tile, a tunnel all
  came down. Stations built at -200 and -1,000. The corridor buy of a 2x2 office estimated and charged €1,471 at
  -1,000.
- An AI at -1,000 on the old ai4sets save: a home, a store, a dead-end and an inner road piece, a town bridge and a
  rail station all went through. The resort hotel was refused as protected, and a house given a removal rating of
  2,000 was refused until the magic bulldozer. A road piece at rating 0 still cost 18.
