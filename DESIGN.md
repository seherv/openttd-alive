# People mod design

Decision record for the people simulation mod on JGR's Patchpack. Source clone in jgrpp/.

Code comments cite `DESIGN.md <Section>`, so find the section with `grep -ril "<Section>" docs/design`.

## Systems

Each system page holds the rules in force today and lists the decision pages behind them. Read it first: it wins
where a decision page disagrees.

- [Industries](docs/systems/industries.md): what industries make and need, crews, hiring, shifts, receiving hours,
  stop reach, freight on call, sizes and giants, farms and sea industries.
- [Town needs](docs/systems/town-needs.md): food, wares, medicine, meals out, building materials and power, the stores
  that hold them, shopping trips, shortage news and hotels.
- [Town life](docs/systems/town-life.md): peeps and homes, the peep day and its trips, ages, weekends, festivals,
  civic buildings, mood, company ratings, moving house, character, sprawl and the night look.
- [Council](docs/systems/council.md): the budget, wishes and rules, rivalry, sponsor sites, the old centre and
  demolition costs.
- [Vehicles and drivers](docs/systems/vehicles.md): the vehicle sets, money, wear, company fuel, drivers, company vans
  and company jobs.
- [World generation](docs/systems/world-generation.md): the land pass, the town pyramid and skeleton, industries by
  region, quarter zones, town shapes for reach, and town, station and district names.

## Other decisions

Roads, ports, airports, lines and the early groundwork have no system page yet. One page per topic: read the index
line, then the page.

- [Decided](docs/design/decided.md)
- [Proposed architecture (pending agreement)](docs/design/proposed-architecture.md)
- [Engine facts that shape the design](docs/design/engine-facts-that-shape-the-design.md)
- [Hook points (src/)](docs/design/hook-points.md)
- [Open](docs/design/open.md)
- [Performance spike (done 2026-10-01, commit 0f418bb on branch peeps)](docs/design/performance-spike.md)
- [Destination routing results (2026-10-02)](docs/design/destination-routing-results.md)
- [Old centre cobbles](docs/design/old-centre-cobbles.md): granite fan road sprites for old centre streets, how they are drawn, engine step
- [Walkers on the map and the peep window](docs/design/walkers.md)
- [Custom airports](docs/design/custom-airports.md): read before any airport work, the engine's limits and the three directions
- [Air traffic control](docs/design/air-traffic-control.md): read before changing how planes share runways, taxiways and stands
- [Modular airports: build plan](docs/design/modular-airports-build.md): read before any modular airport step, its architecture and progress
- [Ports](docs/design/ports.md): read before changing docks, how ships moor or wait, or anything built on water, the engine's limits, the agreed quays, tugs and water depth, and the build plan
- [Water depth](docs/design/water-depth.md): read before changing water tiles, ship paths, loading by draft or the ship set's drafts, the depth model, bands, defaults and the look and dredging rounds
- [River barges](docs/design/river-barges.md): read before adding river ships or push convoys to the ship set, the real classes, their fit to our depths, art sources and the open round
- [Roads and town streets: U-turns, bus bays and lay-bys](docs/design/roads-u-turns-bus-bays-and-laybys.md)
- [Roads and town streets: town streets, main roads, cul-de-sacs, lanes, private cars and the roads checkpoint](docs/design/roads-town-streets.md)
- [Diagonal roads: road pieces at 45° across the grid with a map bit of their own, read before changing road bits or how vehicles drive them](docs/design/diagonal-roads.md)
- [Diagonal road junctions: kinds, corner radii, turns, dead pieces and what a junction's two tiles refuse, read before changing a junction on a diagonal](docs/design/diagonal-junctions.md)
- [Avenues: big towns' main roads as one-way pairs, boulevards and split pairs](docs/design/avenues.md): read before laying or growing an avenue
- [Diagonal rings: town rings and their boulevards laid with diagonal pieces, what it changes in the ring code](docs/design/diagonal-rings.md): read before changing ring generation
- [Diagonal drawing rewrite: one renderer for every diagonal sprite, picked after the 2026-11-22 review](docs/design/diagonal-drawing-rewrite.md): read before changing how diagonal pieces are drawn
- [Walk zones: a stop's walking reach, slices 1 to 3, the pair cache and how far peeps walk](docs/design/walk-zones.md)
- [Highways: motorways, their rules, look and slices](docs/design/motorways.md)
- [Routes by driving time: how road vehicles pick their way, what a slow road, light or turn costs](docs/design/routes-by-driving-time.md): read before changing a road route's cost
- [Highways: interchanges, what players build and how to make the good shapes quick](docs/design/motorway-interchanges.md)
- [Walk passages: footpath plots through blocks](docs/design/walk-passages.md)
- [Roads and town streets: junction crosswalks, traffic lights and zebras](docs/design/roads-junction-crosswalks-and-traffic-lights.md): read before changing crosswalk paint, a light's look, phases or posts, or zebras.
- [Roads and town streets: traffic light hold lines, room and stops](docs/design/roads-traffic-light-lines.md): read before changing where a lit arm holds or what a light refuses.
- [Roads and town streets: traffic light presses, timings, tests and costs](docs/design/roads-traffic-light-tests.md): read before retuning a press or a timing.
- [Private cars: who drives, how many, what traffic costs](docs/design/private-cars.md): read before building anything where a peep drives
- [Car parks: looks, sizes, prices, what they are for](docs/design/car-parks.md): read before building anything where a car parks
- [Cars at the kerb and on store lots](docs/design/kerb-cars.md): read before changing which streets show parked cars
- [Tall blocks and the parking house](docs/design/tall-blocks.md): read before changing which houses a city picks
- [Car parks blueprint](docs/design/car-parks-blueprint.md): cases, parts and joins, read before changing the car park tile or a trip that starts from one
- [Roads: debatable improvements, mini roundabouts, junction turns, more from traffic lights, read before proposing one](docs/design/roads-improvements.md)
- [Step A: what is built and what to watch](docs/design/step-a-status.md)
- [Passenger waits](docs/design/passenger-waits.md): open, why even runs leave people waiting, and idle buses when people wait
- [Timetable periods](docs/design/timetable-periods.md): built, peak, off-peak and low traffic by riders or by hand, why there is no night period, the Leave box and the day tabs
- [Line periods](docs/design/line-periods.md): blueprint, built, the three day plans, the generator of departures and the drawing by riders
- [Festival nights](docs/design/festival-nights.md): agreed, not built, festivals until 05:00, New Year's Eve, and lines that plan for them
- [Rides to shifts](docs/design/shift-rides.md): when a worker leaves for a shift, stays home or quits, what the player sees, and a new line's hours
- [Riders sent the long way round](docs/design/rider-detours.md): when a full link may send riders another way, and which side of the road they wait on
- [Quiet times for changes without stranding](docs/design/quiet-times.md)
- [Development speed](docs/design/development-speed.md)
- [Lines and timetables: line objects, departures per terminus, the four-zone window](docs/design/timetables-and-routes.md)
- [When a vehicle without a line leaves](docs/design/freight-load-rule.md): the 80% load, the early start and the full
  load order. Read before changing when a freight vehicle leaves its depot.
- [Freight waits in a depot without a line](docs/design/freight-waits-off-a-line.md): read before changing how a
  truck off a line runs, or how much freight a vehicle loads
- [Line names: town codes, train and tram names, badges](docs/design/line-names.md): read before changing a line's
  name, code, colour or badge, or the Lines list
- [Passenger trips that follow the lines: honest miss labels, shift rides by the timetable, class runs by the quickest
  links](docs/design/passenger-demand-rule.md): read before changing a miss kind or a class run's fit
- [Loops both ways: twin loops in one line, a Both ways toggle on Loop](docs/design/two-way-loops.md): read before changing line shapes
- [Quarter tiles and backyards](docs/design/quarter-tiles.md): read before drawing or laying quarter tiles or backyards
- [Bridges: the 13 looks to pick from, one price and no speed limit](docs/design/bridges.md)
- [Launcher for friends](docs/design/launcher.md): read before changing the launcher, the server program or how friends join
- [Launcher releases](docs/design/launcher-releases.md): read before making a release or changing the builds on GitHub
- [City transit: room for rail in big cities, trams, sunk tunnels, paid corridors and keeping trains in view](docs/design/city-transit.md)
- [Testing AIs: our own companies for the test saves, in place of the stock AIs](docs/design/testing-ais.md)
