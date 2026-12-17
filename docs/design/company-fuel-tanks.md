# Company fuel tanks

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Step 2 of company fuel ([town-needs-vehicle-wear-and-fuel.md](town-needs-vehicle-wear-and-fuel.md) Checkpoint:
company fuel, step 1 in [../peeps-fuel.md](../peeps-fuel.md)). Read before changing how a depot tank fills or empties,
or how a fuel delivery is paid. The windows and the tank on the map are in [../ui/depot-window.md](../ui/depot-window.md).

## Decided (user, 2026-11-17)

- Every depot has a fuel tank, and an airport's fuel farms are its planes' tank, one pool over all farms of the
  airport. Sizes are real ones: road and tram depots 50,000 L, rail depots 150,000 L, ship depots 300,000 L, each fuel
  farm 1,000,000 L.
- Fuel delivered to a company's station fills that company's depot tanks in the station's catchment, and an airport
  station's own fuel farms, the tank with the lowest fill level first. Since 2026-12-10 tanks share a delivery by
  need with the stop's other takers, see [where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md). A delivery into the company's own tank pays nothing, since the fuel it
  saves is the reward. What no tank takes is sold to a petrol station in reach and paid as now, else it stays aboard.
  Another company's station never fills a tank.
- One cargo, the refinery's fuel (`PETR`), fills every liquid kind: diesel, petrol, jet and marine. Power waits for
  step 3's grid, so electric vehicles keep buying it.
- A vehicle fills at every depot visit, serviced or not, at any depot of its company, a plane at its airport's farms.
  It takes from the tank what it burned since its last fill, burns that first, then buys at the market price. A line
  bus idling in its depot each night takes a night's burn, about 150 L for a big bus. One that visits only at its
  150-day service takes about 2,900 L. A vehicle with servicing off and no depot orders never fills, so it buys all
  its fuel. A new vehicle buys until its first visit.
- Scale: an oil well at its starting rate makes about 3,600 L of fuel an hour of play, enough for about 8 big buses
  (460 L an hour each) or one diesel freight train (about 5,000 L). An A320 needs 2 to 3 wells.

## Built 2026-11-17 (jgrpp e57ff780da)

- As decided, code in [../peeps-fuel.md](../peeps-fuel.md) Tanks. A delivery fills in whole units, the last one part
  spilled into a nearly full tank. A part fill still restarts the vehicle's count, so it buys the rest until its next
  visit. Fuel put in a tank counts as delivered cargo but earns no profit or town effect, and its earlier legs'
  transfer credits come back off the delivering vehicle, so it nets the company nothing.
- A vehicle with servicing off still fills when its driver brings it back to its base depot at a shift end, so
  "never fills" holds only for a vehicle that never enters a depot. A vehicle sent to be sold takes nothing.
