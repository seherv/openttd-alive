# Electric bus

A 12 m battery city bus sold beside the big bus, item 19 of `vehicleset/`. Asked by the user ("i like electric
buses as an option too", 2026-11-16, built from 2026-11-19), shaped in [council-wishes.md](council-wishes.md) The
electric bus beyond the council: dearer to buy, cheap to run, tied to a depot, quiet, a few fewer riders. The diesel big
bus goes off sale in 2035, so from then a town line's new buses are electric.

## Real figures, about 2020

- Price: German subsidy buys of 2018 to 2023 averaged €577,000 net list for a 12 m battery bus (PwC for the BMWK,
  2024). The VDV gave €570,000 against €220,000 for a diesel (2019). Chargers are bought apart.
- Subsidy: Germany's federal bus funding from 2021 pays 80% of the extra cost over a diesel (BMDV, Richtlinie zur
  Förderung alternativer Antriebe von Bussen im Personenverkehr), and Poland's NFOŚiGW grants work alike.
- Sale: Regulation (EU) 2024/1610 wants 90% of new city buses zero-emission by 2030 and all of them by 2035. Coaches
  between towns are exempt.
- Energy: German 12 m battery buses in service draw 1.1 kWh/km in summer and 1.5 in winter, about 1.3 over a year
  (PwC for the BMWK, 2024). A Euro VI diesel 12 m bus burns about 40 l per 100 km.
- Power price: the game's 2020 company price without VAT, €0.12 a kWh, as for the electric trains. Eurostat's
  non-household band ID gave €0.11 for the EU and €0.15 for Germany.
- Riders: since the EU allows two-axle buses 19.5 t gross (Directive 2015/719), a Mercedes-Benz eCitaro weighs
  13.44 t empty and carries about 88 against a Citaro's 106 (Daimler's 2018 premiere and its eCitaro facts). Under the
  old 18 t a Solaris Urbino 12 electric carried 70 against its diesel twin's 110 (Bus Blickpunkt tests, 2020 and 2015),
  the low end.
- Motor: 2 x 125 kW at a ZF AVE 130 axle (Urbino 12 electric, eCitaro), top speed 80 km/h.
- Upkeep: about 30% under a diesel's in Zenobe's and Klimaview's cost models. No measured European figure was found.
- Life: Daimler Buses expects 15 years with one battery change. PwC's study assumes 12.
- Range: about 150 to 270 km a charge in service, at a city line's 15 to 18 km/h, so 9 to 18 hours of running.

## The set's numbers

From `tools/vehiclesets/figures.py` (`E_BUS`, `E_BUS_BURN`, `ELECTRIC_BUS`) and `vehicleset/tools/road_vehicles.py`,
against the big bus, whose real figures are a London double decker's. Money as the game shows it in 2020, at the
default "Running costs: low" and a year at day length 28:

| | Electric bus | Big bus | How |
|---|---|---|---|
| Price | €28,375 | €24,250 | The big bus's and 20% of the gap to €577,000 (€45,125), 1.17 times |
| Running, fuel left out | €2,408 a year | €2,240 | Real hour £30: driver £22, 1.3 kWh/km at 29 km/h, upkeep £4.20 |
| Buy window, with fuel | ~€3,500 a year | ~€5,432 | Fuel driving all day, 9,408 km a year, at 2020 prices |
| Fuel | 130 kWh per 100 km | 41 l | A third of the big bus's fuel line at €0.12 a kWh and €1.10 a litre |
| Riders | 60 | 72 | 72 times the eCitaro's 88/106 |
| Life | 15 years | 14 | Daimler's 15 |
| Power, weight | 340 hp, 13.44 t | 350 hp, 12 t | The real axle's 335 hp in the game's 10 hp steps, the eCitaro's empty weight |
| Speed | 110 km/h | 110 km/h | The big bus's motorway rung, real 80 km/h, no edge either way |
| Sold | from the start | until 2035 | Regulation (EU) 2024/1610 |

- Slower wear: the longer life, since the game doubles running once a vehicle passes half its life, and the lower
  upkeep, the share of running that wear doubles.
- Running and fuel at base prices cost about 77 a seat for every 100 a big bus seat costs, 60 with diesel at the
  market's top, so the e-bus earns more a seat each year and costs more to buy.
- The buy window shows the total with fuel, since running alone made the e-bus look dearer to run
  ([../ui/vehicle-windows.md](../ui/vehicle-windows.md)).
- Measured on the standing save, 4 of each on town 0's line 1 for 2 months (`peeps_line clone 1 8 4 engine
  135`, `peeps_line riders 1`), with 50 riders then: over the second month each drove about 1,630 km, a big bus
  burning 684 l for €910 at the month's market diesel (€1.21 to €1.33) and an e-bus 2,080 kWh for €250, fuel
  then priced as at medium running costs. Riders came
  out even, about 17 a run, so seats never bound there.

## Service interval

- A battery bus is a road vehicle, not a tram, whose consist burns power (`IsPeepBatteryVehicle`). Trams and trains
  draw from wires and keep their type's interval.
- Its default interval falls due within 12 peep hours of running, inside the real range at a city line's pace. In
  economy days at the game's day length that is the whole days in 12 hours less one, since a service falls due a day
  after the interval runs out: 9 days at day length 28, 2 at 76, at least 1. Under wallclock units it is that in
  minutes, at least 1: past day length 9 a minute's 30 days run over 12 hours. A shorter company interval wins, and
  0 (servicing off) stays off.
- `DefaultServiceInterval` (`company_cmd.cpp`) gives it at build, autoreplace, a merger, a reset to default and a
  company setting change, and again when a bus bought in a depot takes a sold one's orders back. A change of the
  game's day length or time units resets every default interval. A custom interval stays.
- Wear doubles while a vehicle's service is due (docs/peeps-code.md Money and wear), but a battery bus's only once
  the road vehicles' company interval has run out too, since a charge falling due is no neglect (`IsWearDue`).
- A line idles its buses in a depot overnight, which services both kinds: on the standing save the big buses at 150
  days were serviced about as often as the e-buses. The short interval sends a battery bus in only on a line that runs
  all day.
- One vehicle's interval goes down to 1 day, so a default of a few days survives the details window's buttons. The
  company setting keeps its 30 day floor.
- The charge itself is the service visit: no range is counted and a bus never runs empty. The power it drew is paid
  at that visit through the company fuel grid (docs/peeps-fuel.md), which needs nothing more for this bus.

## Off sale in 2035

- A set item's `peeps_off_sale/<year>` badge (figures.py `Figure.off_sale`) ends its sale on 1 January of that
  calendar year: `RetirePeepOffSaleEngines` (engine.cpp) clears its `company_avail` and any preview at each month and
  at a game's start, through `PeepOffSaleYear` (`peeps/peep_sale.cpp`), and such a model is never introduced. Only the
  big bus carries one. The year cheat run backwards leaves it off sale.
- A law, not age, so it holds whatever `never_expire_vehicles` and `no_expire_vehicles_after` say, while the set's
  other items still never expire. The off-sale state lives in the saved engine table.
- Buses already running keep going, as a retired item does: a save that runs the big bus loads and runs it. Autorenew
  skips a model nobody sells without an error (`GetNewEngineType`), so a worn one keeps its service visits and runs
  on at double running, until the company replaces it with Replace fleet or autoreplace.
- PeepsAI picks the e-bus once the big bus is off sale (capacity times speed, 60 x 110 against the coach's 40 x 130),
  and its `ReplaceAged` replaces a line's fleet once its model is off sale. On the standing save moved to July 2035
  (`peeps_year 2035`), its 54 big buses were all e-buses a month later.

## Look

- A 12 m single decker in company colours, art in `art/electric_bus/battery/` from a Seedream pick of
  `vehicles.py` `electric_bus()`. The battery packs sit under one light grey roof cover, set in from the roof's edges
  so a body-colour rim and band show round it. That tells it from the retired city bus, whose whole roof is grey.
- Its cut was the first vehicle cut with grain (12% of flat pixels, docs/tools-gemini-art.md). The road vehicles
  the set sells were recut with it on 2026-11-19.

## Waiting

- A council wish that pays part of each electric bus's price, and the clean centre rule
  ([council-wishes.md](council-wishes.md)).
- Quiet: nothing counts noise yet.
