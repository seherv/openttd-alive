# Town character

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Decided (user, 2026-11-16): each town has a character that picks which wishes its council raises and how much it
pays ([council-wishes.md](council-wishes.md)), set by town generation. The character also sets how long its people
accept waiting for a ride: "buses are always late almost everywhere in the world, and with relatively little starting
money there isn't much we can do, but at least we'd notice the rating progression once we start investing more".

## Facts (read 2026-11-16)

- Generation already sorts sites by `SettlementKind` (`src/worldgen/towns.h`): port, plain, river, coast, valley,
  pass, island, land. It picks the town's name and skeleton and is not kept on the town, so a character needs a
  saved field.
- The quarter list already differs by settlement type (world-generation-for-reach.md), and tourism reads coast and
  mountain tags from the same place.
- The rating counts a ride as worked however long the peep waited. Only days of waiting cost, as stranding. A
  commuter with no ride looks again each peep hour until 13:00 and a late ride counts as boarded.

## Proposed (round 2, 2026-11-16, not yet agreed)

Character comes from the place, size is a second axis. A town founded in play gets its character the same way, a
satellite takes its parent's.

- Trade town: a plain or a river crossing. Wants links to other cities, frequent service, a calm centre. Pays most.
- Port: a bay or river mouth. Wants ferries, the quay cleared by rail, island links. Shrugs at trucks and noise.
- Works town: industries in reach at founding. Wants shift buses, night service, freight on rails.
- Resort: coast, mountains, islands. Wants visitors brought in, quiet nights, no trucks on the promenade.
- Country town: valleys and open land. Wants a link to a market town, a clinic run, stocked stores. Small budget.

Patience, the wait at a stop a town accepts, in peep minutes, to tune by playing: country 45, resort 40, port 30,
works 30, trade 20. A village doubles it and a city halves it. A works town judges shift rides harder.

- A ride boarded inside the patience counts in full for the rides half. A longer wait counts less, down to a floor,
  so a thin starter network still earns a fair rating and the top bands need the waits. The floor and the curve
  are set at shaping, against the 250 points of the rides half.
- The rating window names the cause: the typical wait at the company's stops beside what the town accepts.
- The wait is counted at boarding, an event that already exists.

## Decided (user, 2026-11-16)

- The five characters, plus university towns.
- A character shapes the town at generation: its quarters follow it.
- Hotels get built now: "that also reminds me we have no hotels yet, it's a good time to build them".

## University town (user, 2026-11-16: "the university town as described works")

- Generation picks it among mid-size river and plain towns, about 1 in 8, never two as neighbours.
- It holds its university from its founding, whatever its size (user, 2026-12-03). Its hamlets and satellites
  share the character and that one campus. Other towns get one from 10,000 residents
  ([universities.md](universities.md)).
- A campus zone holds the university, a big place of study filled each morning by young residents of the town and
  by commuters from neighbour towns, so it pulls riders in as a works does.
- Wants: night service, cheap frequent buses and trams, trains home (its people visit family more often and
  farther), a clean centre from town size already. Small budget per head. Patience 30 minutes, and night rides
  judged as hard as day ones.
- Needs campus art and a study place kind in the jobs code, shaped before its build.

Hotels are on [hotels.md](hotels.md).

## Build defaults for the character step (mine, 2026-11-16)

- A saved character per town, given after generation places industries, since a works town reads them. Shares to
  aim for on a 1024 map, measured and shown as one map picture: country 35%, trade 20%, works 15%, resort 12%,
  port 10%, university 8%.
- From the place: port from a bay or river mouth, resort from the coast, pass and island towns with the most
  tourism pull, trade from the biggest plain and river towns, works from industries in reach, university as above,
  country for the rest. A town founded in play is scored the same way, a satellite or hamlet takes its parent's.
- Patience in the rating: the wait is counted at boarding. Inside the patience a ride counts in full, then less in
  a straight line down to half at 4 times the patience.
- Shown where each already has a home: the character after the town's name in the town window, and the typical
  wait beside what the town accepts as a cause row in the rating window.
- Then the character's quarters: the old centre as a saved zone with its outline, the resort hotel zone once the
  hotel tiles are in, the campus once it has art.

## Built (2026-11-16)

- jgrpp 47b5531ae9, 4e8f1eed9b, 2f7abc31f4, d5a8b0a9b4, save v76 (`Town::character`, waits in `PEEP`). Code notes
  in [peeps-towns.md](../peeps-towns.md) Town mood and ratings.
- Characters are given after generation places industries, in this order: port (bay or river mouth, topped up from
  coast towns), resort (coast, or a hill town of height 5 or more, scored by sea near, height and rough land),
  trade (biggest plain and river towns), university (mid-size river and plain towns, none beside another), works
  (industries in reach), country for the rest. A town founded in play runs the same picks with the other towns'
  characters kept, so it takes the first character in that order the map is short of and its place fits, with 2,000
  residents needed for trade or university, and country when none is short. A hamlet or satellite takes its
  parent's. A scenario's towns get theirs when it starts as a game, and a save with no peeps data on load.
- Shares on three 1024 maps (seeds 101, 202, 303, 63 to 72 towns): country 35 to 39%, trade 19 to 21%, works 14
  to 15%, resort 12 to 13%, university 8%, port 6% on two maps and 11% on one. Port falls short where few towns sit on
  a coast, and no inland town is made a port to fill it. `tools/worldgen/characters.py` draws a map's characters.
- The wait runs from when a peep starts waiting at a stop (boarding at the home stop, or set down for a transfer)
  to its pickup there, so a transfer wait counts at the transfer stop. It counts for the company of the vehicle
  that picks the peep up, in the town the ride is credited to. A returned reservation waits on without being
  counted twice. Waits are kept over the same daily fade as the rides half, and saved.
- Standing save, 3 months: across 36 company rows in 29 served towns the weighted rides half is 71% of the
  unweighted one (towns 53% to 100%). Trade towns, the biggest with the shortest patience, keep 60 to 66%, ports
  72 to 76%, country and university towns 96 to 97%. The typical wait is 68 minutes. That is more than the quarter
  the build allowed, so it is reported for tuning and not retuned.
- Town window caption: "Sardinero (City)  Port". Local authority window: "Port, accepts a 15 minute wait" above
  the ratings, and a Wait column beside Rides and Food ("92 min"), empty for a company that picked up nobody lately.
