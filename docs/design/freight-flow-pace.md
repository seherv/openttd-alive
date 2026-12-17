# Freight flow pace

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Status: built and merged on jgrpp `peeps` 2026-11-12, directions 1 and 2 and the loading status amendment.

## Agreed (user, 2026-11-12)

- Directions 1 and 2 together: hourly flow and whole output to the stop.
- Loading status amendment option a, the fill time. Recorded in [../ui/loading-status.md](../ui/loading-status.md).

## The complaint (user, 2026-11-12)

- "We probably need to speed up goods loading too. Sometimes it takes entire days for vehicles to full load."

## What the code does

- Loading is fast. A train loads one step every 40 ticks (`gradual_loading_wait_time`, economy.cpp), 5 t per hopper
  per step for coal and ore. A 20 hopper train (500 t) loads 500 waiting tonnes in 5 steps, 200 ticks, about 7 peep
  minutes. Day length does not slow it.
- Supply is what the train waits for. A coal or ore mine makes 500 t a peep day at a full crew, the agreed real size
  (town-needs-stores-demand-model.md: "a vehicle sized to its producer fills within a day"), times its crew output.
- The stop gets only its rating share. `MoveGoodsToStation` multiplies the amount by the best rating, 176/256 on a
  new stop, so about a third of the mine's coal is lost before any train sees it.
- It comes in lumps. `OnTick_Industry` runs from `CallLandscapeTick`, once per day length step, so at day length 76 a
  production run comes every 256 * 76 = 19,456 ticks, 10.8 peep hours, 2.2 a peep day. `TransportIndustryGoods` runs
  from the industry tile loop on the same slow clock.
- Together, a full-crew mine sends a new stop about 155 t every 10.8 peep hours, 344 t a day. A 10 hopper train waits
  for 2 lumps, up to 22 peep hours. A 20 hopper train waits 3 or 4 lumps, 1.3 to 1.8 peep days, about 30 real minutes
  at 1x. At half turnout, twice that.
- The first coal after a new stop starts also waits for the next run, up to 10.8 peep hours. That may be part of the
  "third visit" in [service-start-lag.md](service-start-lag.md).

## Directions

- 1, hourly flow. Industries make and send their output every peep hour instead of every 10.8. Same daily amount.
  The first coal reaches a new stop within the hour and a waiting train's fill climbs every hour. Farm fields, tree
  cutting, NewGRF 256 tick callbacks and animation stay on the slow clock. Cost: about 11 times as many cargo packets
  made a day, each with a destination pick, to measure with the bench. Fill time for a big train barely changes.
- 2, whole output to the stop. The rating no longer throws output away: an industry sends all it makes, and the
  rating only splits it between stops and companies as now. A lone stop gets 100% instead of 69 to 85%, so a train
  sized to its mine fills in a peep day as the demand model meant. A neglected stop still loses cargo, now as waiting
  cargo rotting at the stop. Edge: smooth economy (the user's cfg) grows an industry past 60% transported, and every
  served industry would read 100%, so the build counts transported as what left by vehicle.
- 3, bigger producers. Raise the producer table. It breaks the agreed real sizes, and coal already runs 10 times its
  use on a 1024 map, so the surplus would pile at closed intakes.
- My pick: 1 and 2 together. A full-crew mine then sends 21 t an hour, a 20 hopper train fills in a peep day and a
  10 hopper train in half of one, loading every hour.

## Loading status amendment

The loading status ([../ui/loading-status.md](../ui/loading-status.md)) marks a vehicle white only when cargo moved in
its last loading step. A full-load train between lumps would read grey "Waiting for coal, none here", which is the
confusion the user reported. Proposed: the state counts as loading while the stop received that cargo in the last 2
peep hours, and the status bar says when it fills.

| Option | Map tag | Status bar |
|---|---|---|
| a, fill time (my pick) | `62%↑` white | Loading coal, full in about 9 h |
| b, flow rate | `62%↑` white | Loading coal, 21 t an hour |

"None here" then means no coal reached the stop in 2 peep hours.

## Built

- Code rules are in [../peeps-industry.md](../peeps-industry.md) Hourly flow.
- Transported counts what a vehicle first takes from the stop, so smooth economy grows an industry by what its
  vehicles carry, not by what reached the stop.

Measured on `ai4sets.sav` at day length 76, recalc 16/64: one full-load coal plane (65 t) from mine 67 to power
station 359, traced at the mine's stop for 3 months. Train fill times replay the traced arrivals.

| | Before | After |
|---|---|---|
| First coal at a new stop | 0.08 peep h, from a leftover lump | 0.22 peep h |
| Coal reaching the stop | 374 t a peep day, 64% of output | 571 t a peep day, all of it |
| Gap between arrivals | 5.3 peep h mean, 9.8 max | 1.0 peep h |
| 250 t train from an empty stop | fills in 16.2 peep h mean, 21.6 max | 10.6 mean, 12.0 max |
| 500 t train from an empty stop | fills in 30.9 peep h mean, 43.2 max | 21.1 mean, 22.0 max |

- Station packets from one industry merge in `StationCargoList::Append` while their destination matches, so the
  hourly runs add packet creations, not waiting packets. Timed side by side, 4 months of the standing save at day
  length 76 took 100 s with the old build and 100 s with the new one.
- A recession halves each hour's output and keeps the odd unit for the next hour, so small hourly amounts halve
  exactly.
