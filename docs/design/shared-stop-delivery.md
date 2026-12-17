# Delivery at a stop several industries share

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Which industry gets a cargo when one stop reaches several that take it. Raised by the user on 2026-11-16: at
Fuenteautillos the bugo farm took every soybean and the dairy beside it got none. Bugo farms stopped taking soybeans on
2026-12-15 ([slop.md](slop.md)). The rule stays for every other pair, such as a bakery and a bugo farm after one grain
load.

## The case, measured

- Save `Transportes Fuenteautillos, 2021-05-08.sav`, play build bffc1e5bc4. Station 24, Central lechera de
  Fuenteautillos, sign at 937x122, reaches the bugo farm (industry 174, 939x121) and the dairy (546, 933x119). Both
  take soybeans and work them alone (`peeps/any_input`).
- The save runs JGR's "Cargo delivery distribution mode" at its default, nearest first. The station hands each unload to
  the taker nearest its sign, measured to the nearest tile, a tie going to the lower industry number. That is the bugo
  farm.
- 1,000 units fed at station 24 (`peeps_stationfeed`) all went to the bugo farm. The same fed at station 23, Apeadero de
  Fuenteautillos, which reaches the dairy and not the bugo farm, all went to the dairy.
- Under nearest first only a closed intake passes cargo on to the next taker. The bugo farm works soybeans at the pace they
  arrive, so its 200 t warehouse never fills and its intake never closes.
- The station's ask to the freight planner (`StationCargoWant`) reads the nearest taker alone, so the planner never
  hears that the dairy wants soybeans.

## Why the stores' rule does not carry over

- Stores share a stop by need: each first takes 2 peep days of its own shoppers' use, then bigger stores top up
  ([town-needs-delivery-room-and-stocks.md](town-needs-delivery-room-and-stocks.md), Busy stores first).
- A factory has no need of its own. It works what it gets at the pace of its recent deliveries, 25 t a day at least
  ([town-needs-stores-demand-model.md](town-needs-stores-demand-model.md)), so between two factories "the one that
  needs it more" has no meaning. A need-first rule would first need factories to get a capacity, which changes the
  whole demand model.

## Directions

- A. Even split, one rule for every game. Each unload splits evenly among the takers in reach with room, keeping the
  stores' own-week pass. JGR's balanced mode already does this. The nearest first choice leaves the settings window. The
  station asks the planner for the sum of its takers' wants, not the nearest one's or their mean, so a stop feeding two
  hungry plants draws twice what a stop feeding one does. In play: a 40 t train at Central lechera leaves 20 t at each.
  To feed one plant whole, unload at a stop only it reaches. Cost: small.
- B. The player picks the takers at a stop. On top of A, the station window lists each cargo's takers with a toggle,
  all on by default. In play: switch the bugo farm off for soybeans at Central lechera and the dairy gets the whole
  train. Cost: medium, a saved per-station list, a network command, a window row, and an ask that reads only the picked
  takers.
- C. Input follows output. On top of A, takers whose output a vehicle picks up come first, split evenly, and a plant
  whose product nobody hauls gets what is left. In play: start hauling dairy products and the soybeans follow by
  themselves. Cost: medium, and the player sees cargo change course with no visible cause. Here both plants ship
  nothing, so it splits evenly, as A does.
- My pick: A. It fixes this case at little cost and fits factories working what they get. B can come later if
  steering a shared stop turns out to matter in play.

## Decisions

- Even split by default, and the player picks the takers per stop (user, 2026-11-16): A with B on top.
- Rules for the picks (my defaults, open to change): a switch per cargo and taker, on or off, kept on the station. A
  taker founded later starts on. A stop with every taker of a cargo off stops taking it, and the freight stays aboard.
  The station asks the planner for the sum of its switched-on takers' wants.
- C as a rule is open. My take: skip it. It stacks a hidden rule on the split and the picks, it flips the split each
  time a line starts or stops hauling a product, and the picks already cover what it guesses. Show its signal instead:
  the picker marks a taker whose product nobody hauls.
- Settled in [industry-orders.md](industry-orders.md) (user, 2026-11-16): a shared stop splits by its takers' needs,
  evenly while none has a need, and each taker has an on or off switch in the station window. No larger-share mark:
  a taker whose product nobody hauls stops asking by itself once drying up is built.
- Was open: where the picker lives, the station window (one row per shared cargo, a switch per taker) or the industry
  window (one row per stop that shares an input). My pick is the station window, with the industry window's input
  line saying "switched off at <stop>" when it is.

## Built

- Merged 2026-11-16 as step 1 of [industry-orders.md](industry-orders.md), which holds the measured splits. The
  "Cargo delivery distribution mode" setting is no longer read or shown.
