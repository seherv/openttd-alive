# Routes by driving time

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

- Raised (user, 2026-12-16): in the San Juan autosave, vehicles took the old 80 km/h road beside a 130 km/h motorway.
  For a coach the old road was 6 tiles shorter and 165 ticks slower.
- Cause, the same in stock: the road search compared the vehicle's km/h with the road's limit in half km/h. An 80 km/h
  road counted as 160, as good as a motorway to every vehicle, and a 50 km/h street cost too little.
- Agreed (user, 2026-12-16): count real driving time. Traffic stays out, "a primitive version of that would already do
  wonders". Traffic means measuring every road over time and vehicles changing their way as it moves.
- A tile costs its length times the vehicle's top speed over the road's limit, so a 130 km/h vehicle pays 1.6 tiles for
  a tile of 80 km/h road. The vehicle's order speed limit and a bridge's limit count too.
- Lights, bends, hills and stops on the way are scaled the same, so vehicles still pick the shortest way in a town whose
  streets all have one limit. Unscaled, these costs weigh less than half as much there as before.
- A turn in a stop costs a flat tile of time (the 20 ticks measured in roads-u-turns-bus-bays-and-laybys.md) plus the
  2 tiles of detour, which scale. Scaled whole, buses drove round the block where turning was 50 ticks quicker.
- Converting a road to another type makes every vehicle look for its way again, since its limit may have changed.
- A company van's turn scales whole, since the round planner counts it as 2 tiles at the limit of the road it turns on.
- The round planner times legs by driving time too (user, 2026-12-16), so it plans the road the van takes:
  [peeps-vans.md](../peeps-vans.md) Rounds.
- A depot search still counts tiles, since its limit is how far a vehicle goes for service. With driving time, a fast
  vehicle in town looks less than half as far.
- A bend costs 1 tile and a climb 2, as in the base game, not the time they really take, so a pick can still lose a few
  ticks.

Measured 2026-12-16, old against new, median ticks of trips with no depot visit:

| Trip | Old | New |
|---|---|---|
| Milk lorry, Soto del Mochuelo to Casas de la Vaca | 4519 | 4093 |
| Bread lorry, San Juan to Túnido-Mota | 3229 | 2973 |
| Coach, San Juan to Túnido-Mota | 2051 | 1886 |
| Coach, back | 1978 | 1944 |
| All 209 legs of that save | 147154 | 146019 |
| All 385 legs of the standing save, 4 months | 250599 | 250244 |

- The slowest change by route is a bus whose round grew 63 ticks, since it now drives round other stops on its way.
  Passing a stop costs 8 tiles, as in the base game.
- A search looks at 30 road pieces instead of 20, and at most 2006 of the 10000 it can. That is 3 microseconds a tick on
  the standing save. Vans were as late as before.
