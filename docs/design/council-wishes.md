# Council wishes and rules

Current rules: [Council](../systems/council.md). This page records how they were decided.

Decided (user, 2026-11-16): direction C of the local authority rework ([local-authority.md](local-authority.md)).
Every council item is a wish: what the town wants, what it pays while met, what it charges while ignored. The
town's character ([town-character.md](town-character.md)) picks which wishes it raises. Nothing is refused.

The user's own examples (2026-11-16): more trains, motorway access, less waiting times, since generation already
lays many of a town's roads.

## Proposed examples (round 2, 2026-11-16, not yet agreed)

Service wishes, paid per rider or by the month:
- A train to a named city. Read from missed rides naming that town and from family and leisure pulls.
- More trains: so many departures a day on a line the town already has.
- Shorter waits: the typical wait at the town's stops inside its patience.
- A stop in a quarter with no stop near home. The quarter is outlined on the map.
- Night service: rides home after 23:00 for night shifts and evenings out.
- Workers to an industry in reach with open jobs and no route.
- A clinic or grocery run from a village to the nearest town that has one.
- Visitors: a direct line from a city or an airport to a resort.
- A ferry to an island town.
- Room: riders left behind by full vehicles ask for bigger ones, a tram where buses fill.

Building wishes, where the council pays a share once the thing carries traffic:
- Motorway access: a junction within reach of the ring road.
- A bypass that takes through trucks off the main street.
- A second bridge in a river town.
- A station on a green strip, with the land free against a station opened in a year (the land deal).
- A tram down the main avenue of a city.
- No level crossings on main roads in town: a bridge or a sunk line instead.

Supply wishes, paid per delivery on top of the freight's own pay (industry-orders.md owns how freight finds buyers):
- Stores stocked with the food or goods the town misses.
- Power from a station in reach.
- Materials at the builders' yard while the town waits to grow.

Rules, which pay while kept and charge while broken:
- Trucks off the old centre: under so many a day pays, each truck over it costs a fee.
- Quiet nights: no landings from 23:00 to 6:00, and the same for freight trains through town. The airport noise case.
- Clean centre, from a city's size: diesel buses in the old centre pay a daily fee, electric buses and trams none.
- Barriers: level crossings in town closed under so many minutes an hour.
- Old centre: its houses cost several times more to clear.
- Stopping trains: a village on a main line wants so many trains a day to stop.

Each rule counts at an event the game already has, a vehicle entering a marked tile, a landing, a boarding.

## Rivalry (asked by the user, 2026-11-16: other ways than bribes and exclusive rights)

- Tender, in place of exclusive rights. A big wish (a city's bus network, the airport link) goes to tender for some
  years. Each company names the monthly sum it would take, the lowest wins and holds the pay. The loser may still
  run there, unpaid.
- Takeover. A holder that meets its wish under half for 3 months loses it, and the council offers the rival a bonus
  to take it.
- Lobby, in place of the bribe. A company pays the council to raise a rule its character allows, such as trucks off
  the street the rival's trucks use, or quiet nights at the rival's airport. The rule binds everyone, the lobbyist
  too, once per town a year. The rival answers by building.
- Leak. A lobby has a small chance to reach the news with the company's name, and the town's rating of it dips.
- Sponsor, in place of fund buildings and the statue. A company pays for something the town wants, a park, a sports
  field, a clinic, and its standing there rises, so peeps choose its stops where both serve.

Exclusive rights as they are would strand the rival's riders, which the sim then punishes twice.

## Decided (user, 2026-11-16)

- The rules above: "i like your rules".
- Rivalry: "i like tender, takeover, lobby and sponsor". The leak was not picked and stays out. Exclusive rights and
  the bribe go with the other vanilla actions.
- First wishes ("yours work"): a train to a named city, shorter waits, a stop in a quarter, workers to an industry,
  and the rule trucks off the old centre.

## Clean centre needs an electric bus (asked by the user, 2026-11-16)

- The road set sells a big bus and a coach, both diesel, and the city bus is off sale. Trams are its only electric
  road vehicles. Electric vehicles charging at a depot are part of the company fuel build
  (town-needs-vehicle-wear-and-fuel.md), with no electric road vehicle yet.
- Proposed: an electric city bus comes with the company fuel build, smaller and dearer than the big bus, with no
  fuel line. A council raises the clean centre rule only once that bus is on sale. Until then no town raises it.
- Built 2026-11-19: the battery city bus ([electric-bus.md](electric-bus.md)), then the rule
  ([council-clean-centre.md](council-clean-centre.md)).

## Seeing the old centre (asked by the user, 2026-11-16: "how do i know what the old centre is at a glance")

- Fact: the old centre quarter has no tiles yet (quarter-zones.md), so today nothing marks it.
- A, cobbles (my pick, with B): the old centre becomes a saved zone, the core round the main square. Its streets
  are drawn cobbled and its houses are the old centre tiles. The edge is where asphalt turns to cobbles. A street
  entering it carries a small continental no-trucks sign once the rule runs.
- B, outline on demand: a dashed outline in the council's colour while the wish row is hovered or clicked, and
  while a road vehicle's orders or a road build tool are open in that town. Needs no art, so it comes first.
- C, a tint always on: dropped, it would colour every town on the map for one rule.

- Decided (user, 2026-11-16): "do both for the old centre". B comes with the first wishes, A with the old centre
  art.

## The electric bus beyond the council (asked by the user, 2026-11-16)

Asked: "not entirely convinced about the electric bus, if the only benefit is pleasing the council. would it have any
other incentive in the real world? maybe MUCH lower running cost?" Real 12 m city buses around 2020, rough figures
from memory, to check before they set numbers in the set:
- Energy: diesel about 40 l per 100 km, electric about 1.2 kWh per km, so about a third to a half of diesel's cost
  per km at depot power prices.
- Upkeep: about a fifth to a third lower, with fewer moving parts and brakes spared by the motor.
- Price: about twice a diesel's. Public money covered much of the gap, and EU rules from 2021 make public buyers
  take a share of clean buses.
- Range: about 150 to 250 km a charge, so it lives near a depot with chargers.
- Riders: a few fewer, since the battery's weight eats into the load.
- Quiet, with no exhaust in the street.

Proposed for the set, as what the bus is and does:
- Dear to buy, cheap to run: about twice the price, a fuel line about a third of the big bus's at market prices,
  and slower wear.
- Tied to a depot: it charges at its service visit and its service interval is short, so it wants a depot near its
  line. No running-empty mechanic.
- Quiet: it never counts against quiet nights or a clean centre.
- A council can raise a wish that pays part of each electric bus's price for lines in its town, as real councils
  did.
- Under the decided company fuel build both fuel lines fall to zero on the company's own supply. The electric
  bus's supply is the coal the company already hauls for the town's power, the diesel's is an oil chain of its own.

Decided (user, 2026-11-16): "i like electric buses as an option too". The bus comes with the company fuel build,
its figures checked against real ones first. The clean centre rule waits for it.

## Built beyond the first wishes

- Old centre (built 2026-11-17): a company that clears a house with any tile in a town's old centre pays 4 times the
  house's clearing cost, plus the land. The 4 is my default, one constant (`OLD_CENTRE_CLEAR_FACTOR`). It binds every
  town with an old centre and is no council item, so it pays no one and shows in no list.
- Where it shows: every old centre on the map gets the white dashed outline while a clearing tool is picked. A house's
  land information adds "Old centre: clearing costs 4 times as much", and its cost to clear, the bulldozer's estimate
  and the corridor's estimate give the raised sum.
- Pays as before: the town clearing or replacing its own houses, the scenario editor and world generation.
