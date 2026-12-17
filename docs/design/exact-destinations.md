# Exact destinations

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Cargodist today: demand per (origin, destination) pair goes through MCF, then FlowMapper (linkgraph/flowmapper.cpp) folds every path into per-origin next-hop shares at each station. The destination is lost at that step. Totals per origin come out right, single packets do not.
- Decided: destination-aware cargodist. MCF keeps the destination on each path, FlowMapper writes next-hop shares keyed
  by destination (with loop-free rules or keyed by origin and destination), CargoPacket gains a destination station,
  Stage looks up by destination, rerouting handles broken links. Keeps capacity-aware path spreading. Touches mcf.cpp,
  flowmapper.cpp, FlowStat, cargopacket, Stage, reroute, station GUI flow view.
- Built (commit 3a1e54c on branch peeps): source routing. MCF records every pushed path as a route of its origin node.
  FinaliseJob installs them per origin station as a CargoRouteTable (src/cargoroute.h), each route a hop list ending at
  the destination with a monthly flow. A packet carries destination, route station and route ID. Stage reads the next
  hop off the route. A route the latest plan repeats keeps its ID, one it drops goes stale and lives on while any packet
  still refers to it. Save feature XSLFI_CARGO_DEST v2, stock JGR refuses these saves, stock and vanilla saves load with
  old flows dropped and old cargo undirected until the next plan.
- Route loss rule: a packet whose route is gone, broken ahead of it, or does not lead on from the station it is at
  replans there (RouteFinder). It takes another usable route to its destination, from the station's own table or any
  other origin's route that passes through here, else a route home (first_station), else it drops its route and waits
  under the "any station" key, where loading skips it. A broken route records the first dead hop, so cargo already past
  the break carries on. Link death (stale link removal, station deletion) marks routes and reroutes waiting cargo. A
  deleted station releases cargo bound for it as undirected. At the next plan, waiting cargo follows its route if it
  still holds, else replans the same way, and cargo the plan cannot serve towards its destination or home picks a fresh
  route like stranded cargo does aboard a vehicle. New cargo only draws from the station's own table, and only routes to
  a station that takes the cargo now (2026-10-07). A station the plan sends nothing from, or nothing to a station that
  takes it now, creates undirected cargo. Measured on the 20-year 4-AI save: without the fresh pick, waiting cargo at
  stations that had routes climbed to 20k in ten months, with the finder it stays under a few hundred and drops at every
  plan. Cargo cannot be delivered at its origin, so a route whose destination is the packet's origin is never picked for
  stranded cargo.
- Order edits (2026-12-16): routes know nothing of an edit until the next plan, so cargo first asks its own vehicle
  (`RideAhead`). It stays aboard when the vehicle still calls at its destination, or at a stop left on its route, before
  it is back at this one. Before, a stop added to a grocery truck's orders put all its vegetables off at the dairy, and
  a stop taken out of a bus loop put all 44 riders off one stop early, where 25 now ride on.
  - It still gets off at a transfer or unload order, when a line vehicle empties for its depot, and when the vehicle no
    longer goes there.
  - It still changes vehicles where another running vehicle's orders drive straight to its next hop.
  - A stop only a conditional order leads to counts up to the stop the vehicle came from. Counted further, food for a
    skipped shop rode round for as long as the condition held.
  - Turned down: killing the old links at the edit, since riders waiting with no route are sent home before the new plan
    is in.
- Freight stuck with no route (2026-12-16): a stop that makes none of a cargo never gets routes for it, so freight put
  off there waited for good. A grocery truck's abattoir stop held 1 t of vegetables and 1.4 t of bread for nearly two years.
  Now a vehicle that pulls in and goes to the freight's destination itself takes it along, as far as it has room
  (`SendUnroutedFreight`). The destination must still accept it.
  - Only stops the vehicle is sure to reach count. Freight for a stop behind a conditional order waits, or it would be
    picked up and put off again lap after lap.
  - Freight tagged for a vehicle and left behind goes back to waiting at the next plan.
  - On-call lines do not count it as supply, so it goes along only when the line runs for other freight.
- Built (2026-12-02): small suppliers keep their routes. A node's supply counts sixteenths of a unit
  (`LinkGraph::SUPPLY_PARTS`), since `LinkGraph::Compress` halves it and in whole units a supplier of a few units a
  month read 0 at most plans, got no routes and sent its freight undirected to the first stop that took it. The
  freight reach round showed it (T23 of [freight-stop-reach-cases.md](freight-stop-reach-cases.md)), where a greenhouse
  feeds two village shops through one van and some plans gave neither shop a route. With sixteenths every plan routes
  to both, and the shops took 32 and 30 units in 4 months.
  A floor of 1 did not fix it, since the demand step hands a supply of 1 whole to the first taker past its accuracy
  count, the same shop at every plan. A freight job scales edge capacity by the same 16, so MCF keeps its ratio of
  demand to capacity, and `FlowMapper` divides route flows back to whole monthly units. Passenger jobs take demand
  from the peeps' trips, so they count whole trips as before (`LinkGraphJob::FlowParts`). Picked over a supply read
  from industry output, which would need edge capacity as a rate from vehicles too, and over orders per crate, which
  gain nothing while a graph replans every game day or two and a farm sends a batch every 3.5 game days. A store
  still asks by its shelf (`PeepShelfWant`), not counting freight already bound for it. No harm seen yet.
- The GUI planned view, the link graph overlay and the script planned-flow API read a per-station next hop summary built at plan time, and walk the graph's route tables for origin and destination breakdowns.
- Measured 2026-10-02 on the 20-year 4-AI save: one planning cycle needs 15.6k destination tables, or 34.7k tables keyed by origin and destination (2.2x). Largest graph, 102 nodes, 2864 vs 6206.
- Decided 2026-10-02: each passenger and freight bundle follows its own route, chosen when it starts the trip. Freight's
  home is the station it was picked up from (first_station). Decided method: source routing. The planner's MCF already
  pushes flow along concrete paths per origin and destination, so it records those paths as numbered routes with flow
  shares at the origin. A packet stores a route index, and every station reads the next hop off the route. Loop-free
  because each route is a simple path, a peep's personality can pick among the routes later, and rerouting at a broken
  link picks another route to the same destination from that station, else heads home, else waits for the next plan.
  Replaces the per-destination tables below.
- Superseded open item: loops. Tables merged per destination across origins can bounce cargo between two stations, and
  pruning can leave a fixed loop until the next plan. Options: (A) keep per-destination tables and add a per-packet
  transfer counter, cargo gives up its destination after N transfers, recommended; (B) key tables by origin and
  destination, loop-free by construction since MCF eliminates cycles per origin, memory grows with origin-destination
  pairs through each hub, unmeasured.
- Known cost: more packets per station (destination and route are part of the merge key) and StationCargoList::Append
  scans a sublist on every append. Measured no slowdown on the 20-year AI game. Stale routes referenced by cargo that
  never gets loaded accumulate slowly (5.8k after a year on the AI save, about 60 bytes each).
- Rejected: per-trip path search (Simutrans, YACD style), CPU grows with trips and loses capacity spreading. Porting
  michi_cc's YACD branch (github.com/michicc/openttd, yacd_wip2, last commit 2024-12-21): thousands of commits behind
  master, routing is a skeleton. Useful as a reference for town and industry demand links.
