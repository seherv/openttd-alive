# Linked production

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Step 2 of [industry-orders.md](industry-orders.md): producers work to what their buyers need and no more, and a plant
stops asking while its product sits unsold. The user gave the go on 2026-11-16 to build steps 2 and 3 without further
rounds, so the rules below are my defaults inside the agreed design. Each default the user may want to change is marked
(default).

## The rules to build

Jobs, crews, intakes, the delivery rule and the sold figures stay as step 1 left them.

- Linked rate. Each product of each industry gets a linked rate, units a peep day: what the takers its lines reach
  need, shared with the other suppliers on those lines. Worked out for the whole map once a peep hour, from saved
  state only, and saved.
  - A freight network is one link graph of that cargo, the stops joined by lines that carry it.
  - A network's need is the sum of the step 1 needs of the takers at its stops, switched off takers left out. A taker
    in reach of several stops of one network counts once. One in several networks splits its need evenly among them.
  - A network's supply is the sum of what each supplier with a stop in it can make a day. A producer can make its
    table amount times its crew's output. A plant can make what a day's work of its stock gives at its pace and crew,
    and nothing while the stock that work needs is empty.
  - A supplier's rate in a network is what it can make times need over supply, never more than it can make. With stops
    in several networks, the sum, capped the same.
  - A stop where houses take the cargo needs all on offer (default), since houses have no need figure.
- Making. Each hour an industry makes the smaller of its crew's hour and its linked rate's hour, and keeps the part of
  a unit left over. A plant works its stock no faster than its best linked product allows (default: the largest, as
  step 1's flow does), so a by-product nobody buys never stops the main one.
- The store. A product no stop takes still goes to the producer store, until it holds two peep days of what the crew
  can make. Then the industry stands idle. The store no longer throws the older day away, so a farm found late still
  has its two days ready.
- The ask. An input whose need is 0 asks the freight planner the least, so its stop draws no freight for it. Cargo
  dropped there anyway is still taken while the warehouse has room, as agreed.
- Industry window, the production line, kept short:
  - Making all it can: unchanged.
  - Making less: "1,200 of 2,800 litres of milk a day", then the transported share and the ready figure as today.
  - No network or no taker in it: "no buyer in reach" in place of the rate, then the ready figure.
  - A taker in reach, none needing any: "buyers need none".
- Growth and closing (default, 2026-11-17). A product is held back when it could make some and its buyers need
  none, no buyer is in reach of its stops, or its linked rate is under what it can make. A held back product neither grows nor
  shrinks at the monthly production change, and its industry counts as working, so a plant never closes for standing
  idle while its buyers hold it back. A product that sells all it can make follows the old rule, so an industry grows
  until its buyers need no more. An industry with no stop, or a plant with an empty stock, fades as before.
- Before the first hourly pass (a new industry, a new crew, an older save) an industry makes at its crew's full pace.
- A taker behind a closed intake still counts its need. Its need reaches 0 only at a full base stock, 8 days of pace.
- An industry whose set gives it a production callback is left out, since a rate cannot hold a callback back. None of
  our sets has one.
- No new settings.

## What follows in play

- A half chain fills the plant's warehouse and its store, then the plant and its farm stand idle.
- The Fuenteautillos bugo farm, with nobody hauling bugos, stops asking for soybeans once its store and base stock
  are full, so the dairy gets the whole delivery with no switch. That is direction C of
  [shared-stop-delivery.md](shared-stop-delivery.md).
- Freight money falls, since freight is capped by what towns use. [town-needs-money.md](town-needs-money.md) is
  measured on the old flow and needs measuring again by play.

## Checks

- Fuenteautillos save: the bugo farm fills and stops asking, and soybeans fed at station 24 then all go to the dairy.
- A mine linked to a power station makes what its towns want, not its table amount. An unlinked farm holds two days
  and stops. Two suppliers of one buyer share its need by what each can make.
- A reload keeps the rates and the store. Sync 16 months, since the save changes. Regress with the bench.

## Built (2026-11-17)

- jgrpp faebbe9c49 (rates, making, the store, save v78), 7c585a0645 (industry window lines), fac5ee17d6 (held back),
  8360d926fd. Code rules in [../peeps-industry.md](../peeps-industry.md) Linked production.
- Held back is decided in the hourly pass and saved, so the monthly change reads the same answer everywhere. Only the
  smooth economy, the game's default, skips a held back product's change. A stop counts while it has a rating for
  the product, so a plant beside a stop no vehicle calls at any more fades once that rating lapses.
- Measured on Fuenteautillos at day length 76:
  - The unserved bugo farm fills to 255 bugos, two days of its 127, and stays there for 3 months.
  - With its soybean stock full the bugo farm needs 0, and 1,000 soybeans fed at station 24 all go to the dairy.
  - Two farms on one soybean network of need 30.0 and supply 56.2 get 21.8 of 40.9 and 8.1 of 15.3.
  - The dairy, with no buyer in reach, keeps its level and renews its last year of work while making nothing.
  - All 793 product lines read the same before a save and after loading it.
- Standing save: 846 of 856 products have no stop and stand idle after two days. Coal mine 158 makes 0.6 a day for
  its power station's towns against 255.6 it could. Sync 4 months matches, 4 products held back each month.
- On the merged commit, `regress.sh` at 16 months: server and client match every month, the play test and its reload
  pass 6 months.
- A store's need rounds up to one 16th of a unit a day while its shelf sells anything (jgrpp b773f70635, default).
  Rounded down, a small town's clinic needed 0 medicine and the pharma lab made none.

## Opening need (open, 2026-12-10)

- With real daily amounts ([longer-peep-day.md](longer-peep-day.md)) the 25 t base pace a factory keeps 8 days of is
  a day's bread for 100,000 people. On the San Juan del Goy save 23 bakeries open asking 575 t of grain a day, against
  40 t the map eats.
- A, from the crew (my first pick): 0.25 t of input a worker a day, the rate of the sized food types. Every bakery asks
  6 t, still 3.6 times what the map eats.
- B, from the towns (the user leans this way): the base pace is what the buyers its lines reach need of its product,
  turned back into input. Power stations and stores already work this way. A bakery serving 2,000 people asks 0.5 t.
- C, none: a factory asks only its flow.
- B keeps the wake-up ([service-start-lag.md](service-start-lag.md)) and the farm's 2-day store
  ([producer-store.md](producer-store.md)). It replaces two rules of [industry-orders.md](industry-orders.md): a half
  chain no longer pays for a week, and an empty plant with no buyer asks nothing.
- Room under B, my pick: as a power station, 8 days of the pace, at least 52 t while buyers want any, none without.
- Proposed with B (2026-12-10), not agreed: one demand rule, people at the end and every taker orders for its buyers.
  A factory's need becomes its buyers' need from the hourly survey plus a refill to 8 days of it, so the sold-average
  flow and the 25 t base go. Factories take the power station's room rule. The input line names who the need is for.
- Agreed (user, 2026-12-10): B as one demand rule, with stock lengths by cargo and the same at every building: fresh
  3 days, made goods 7, bulk 14, platforms 14 days of everything. Factories and power stations keep room for two loads
  while anyone needs some. Diagram: [demand-rule.html](demand-rule.html).
- Agreed (user, 2026-12-11): an input that spoils in stock gets no two-load floor, its room is its stock target.

## Blueprint

Parts, joins and cases of the one demand rule: [demand-rule-blueprint.md](demand-rule-blueprint.md).
