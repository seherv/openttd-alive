# Company fuel grid and price

Step 3 of company fuel, agreed 2026-11-19 (user). Electric vehicles charge free from a power credit the company's coal
makes, and one market price for liquid fuel follows the oil that reaches the map's refineries. Steps 1 and 2 are in
[../peeps-fuel.md](../peeps-fuel.md) and [company-fuel-tanks.md](company-fuel-tanks.md).

## Power credit

- Coal a company delivers to a power station makes power credit for that company there, 2.5 kWh a kg, a 2020 hard coal
  plant's 0.4 kg a kWh. The credit is power on the grid, not coal kept anywhere (user).
- The credit fills first, unpaid, up to its room of 500 MWh (200 t of coal), and the rest sells to the station as now.
  Since 2026-12-10 it shares the coal by need instead, see [where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md).
  Like tanked fuel, the credited coal counts as delivered and sold for the mine's needs, and the transfer shares are
  paid as for a sale, so it earns the company only the power.
- A company's credit at a station starts at its first charge in that station's reach, so a company with no electric
  vehicles sells all its coal.
- A depot is on a station's grid within 128 tiles of it, the towns' reach rule without their nearest station at any
  distance.
- At every depot visit of its company, a vehicle that burns power takes what it burned since its last fill from the
  credits in reach, nearest station first, as its own power, the way liquid fuel comes from a tank. It burns its own
  power first and buys the rest at €0.12 a kWh, risen with inflation. A van never charges.
- A closed power station drops its credits, and so does a company that closes or merges.

## Market price

- One factor sets the diesel, petrol, jet and marine prices for every company. Power keeps its fixed price.
- Supply is the fuel made from the oil anyone delivers to any refinery on the map, 750 L for 1,000 L of oil. Burn is
  the liquid litres every company's vehicles burned, own fuel included. Both sum the last 3 months.
- Each month the target is the square root of burn over supply, held between 0.7 and 1.5, and the factor moves toward
  it by at most a tenth of itself. Diesel then runs from €0.77 to €1.65 a litre. With no burn the target is 1, or 0.7
  when oil came in. With burn and no oil it is 1.5.
- Every fuel price follows the "Running costs" difficulty as running costs do, 0.75 at the default low (user,
  2026-12-10). There diesel runs from €0.58 to €1.24 a litre and power costs €0.09 a kWh, and a set's split of its
  running into running and fuel holds at every level.
- The math is integer only, since the friend plays on Windows.
- Residents stay out of the burn (measured 2026-11-19). A resident buys 48 L a game year at day length 28, and a 1024
  map holds 290,000 to 450,000, so 14 to 22 million L a year. A busy company with 100 road vehicles, 10 diesel trains,
  5 ships and 5 planes burns about 640,000 L. Counting residents would hold the price at the top unless nearly every
  oil well were hauled.

## Shown in game

Picked windows and news (user, 2026-11-19):

- Depot window: the power credit sits at the right end of the fuel line, so the window keeps its two footer lines
  (user, 2026-11-19). The layout is in [../ui/depot-window.md](../ui/depot-window.md) Footer.
- Power station window: a line for each company with credit there, with its MWh.
- Finances window: today's diesel price under the Fuel row, and whether oil at the refineries is short, even or
  plentiful.
- News: a price item whenever the factor has moved a tenth from the last price reported.

## Build

- Save version 96, claimed in [../peeps-save.md](../peeps-save.md) Version claims.
- Built 2026-11-19 (jgrpp 458b7013cc, caf04b3a69): credits, the draw at depot visits, the market and every window
  above. The factor steps by a tenth of itself, oil reads short above a target of 1.1 and plentiful below 0.9. Only
  the station owner's coal fills a credit, as with tanks. A station whose power station has closed its coal intake still
  takes coal while a credit there has room. Details in [../peeps-fuel.md](../peeps-fuel.md).
