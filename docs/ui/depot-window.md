# Depot window and fuel tanks (2026-11-17)

Decided (user, 2026-11-17), with company fuel tanks ([../design/company-fuel-tanks.md](../design/company-fuel-tanks.md)).
Read before adding anything to the depot or hangar window, or a fuel mark on the map. The depot window must not crowd:
a new figure joins one of the two footer lines or a tooltip, never a new line.

## Footer

Two lines under the vehicle grid, always both, so the window never changes height when vehicles start waiting.

```
 Mechanics: 2 of 2   05:00 100%    2 waiting, 3 vans out
 Fuel: ▕████████████░░░░░░░▏ 32,400 L to 14 Jul    │  Power: 340 MWh
```

- Line 1, staff: the mechanics and their shifts as today, and at its right end the driver waits and vans out. They
  replace the line "2 waiting for drivers, 3 vans out" that showed only while someone waited. Blank on the right while
  nobody waits.
- Line 2, fuel: a thin bar filled to the tank's level, its litres, and beside them the date the tank runs dry if
  its vehicles keep asking as much as over the last peep day. The date reads `to 14 Jul`, `filling` while deliveries
  outrun what vehicles take, or `full`. An empty tank reads `empty, vehicles buy` with an empty bar.
- The fuel line's tooltip: "9 vehicles fill here, about 2,900 L a day. 24,000 L delivered this month."
- Power (user, 2026-11-19, [../design/company-fuel-grid-and-price.md](../design/company-fuel-grid-and-price.md)): for a
  year after one of its vehicles last charged at the depot, line 2's right end reads the company's credit in reach,
  `Power: 340 MWh`, or `Power: no grid, vehicles buy`. The labels keep their colons like `Mechanics:`, and the bar
  starts just past `Fuel:` (user, 2026-11-19). Fuel and power must not read as one running line (user, 2026-11-19): a
  thin vertical divider, the panel's dark shade and the text's height, stands between them, with a wide gap on each
  side, and the power figure keeps to the right end. The tooltip adds "Power from Granway Power Station, 2 vehicles
  charge here." The minimum width reserves the widest power figure, so the window may grow wider but never taller.
- A hangar has no mechanics line, so it shows one fixed line, the fuel line labelled `Fuel farm` and reading its
  airport's farms together, or `No fuel farm, planes buy fuel`. While planes wait for crew, the waits take the right
  end and the date moves into the tooltip.
- The window's minimum width fits line 1 at three shifts with its waits, and line 2 with its date and power.
- Built 2026-11-17 (jgrpp e57ff780da): both lines, the hangar line and the tooltip. "Vehicles fill here" counts the fill
  visits of the last peep day, and the state stays blank while the tank neither empties nor fills. The rising litres
  show beside a sale's income on a split delivery, but a stop that also pays a transfer shows the transfer text alone.
- Built 2026-11-19 (jgrpp 458b7013cc, 455e133be4, d1d6a4b3ee): power and its divider, and the tooltip line. Power
  shows for a year after a vehicle last charged there, so a depot its vehicles seldom visit does not blink. Looked
  fine to the user in game (2026-11-19).

## Vehicle grid

- The van due times under waiting vehicles go. A waiting vehicle keeps only the walker mark: company colours while its
  driver is on the way, orange while walking in, red when no driver can reach the depot.
- Hovering a waiting vehicle shows "Paula Álvarez Marín, van due 16:17" or the walking or unreachable wording.

## On the map

- Rising litres: when a delivery fills a tank, "+12,000 L" rises over the delivering vehicle where its income would.
  A delivery split between a tank and a petrol station shows both.
- A tank beside every depot. Picked (user, 2026-11-17): a fuel corner. The base set's road, tram and rail depots draw
  a little narrower along their near long wall, and the tank stands on a concrete pad between that wall and the tile
  edge, lying along the depot (look b, `art/depot_tank/`). The narrowed walls are cut from the stock OpenGFX sprites in
  code, with no Gemini round ([../sets-depot.md](../sets-depot.md)). A depot that another set or climate redraws keeps
  its own look and draws no tank. A ship depot keeps the tank on its roof.
- The tank shows its state by colour, with no mark over the depot. Picked (user, 2026-11-17): the owner's company
  colour while it holds fuel, gray while it holds none, white for a gray company.
