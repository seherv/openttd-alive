# Industry orders

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Industries ordering their inputs and companies filling the orders, in place of trains dumping cargo at whatever takes
it. Raised by the user on 2026-11-16 from the shared stop case ([shared-stop-delivery.md](shared-stop-delivery.md)).
Agreed 2026-11-16: supply links, built in three steps. Step 1 is built.

## The ask (user, 2026-11-16)

- Industries place orders for the input they need for the day, as real companies do, and transport companies try to
  fill them explicitly.
- Dumping extra cargo at a stop may still be allowed, under rules taken from what the real world does.
- Transport should be active, not passive: not a train shuttling back and forth forever, but service that makes
  things happen, as sending a bus to an industry wakes it up ([jobs-online.md](jobs-online.md)).
- It deserves a much bigger discussion than the shared stop, and it should solve that case too: which industry gets a
  delivery, how a player shares one stop between takers, and how one taker gets a larger share.

## Read before discussing

- Factories have no need of their own today. They work what arrives at the pace of their recent deliveries, 25 t a day
  at least ([town-needs-stores-demand-model.md](town-needs-stores-demand-model.md)).
- The freight planner already routes freight by station wants (DESIGN.md Cargodist share slice, in
  [industry-workers-step-a-stage-6.md](industry-workers-step-a-stage-6.md)), and stores already share a stop by need
  ([town-needs-delivery-room-and-stocks.md](town-needs-delivery-room-and-stocks.md), Busy stores first).
- Output flow and the producer store: [freight-flow-pace.md](freight-flow-pace.md),
  [producer-store.md](producer-store.md). Freight line supply rows: docs/line-supply.md.

## What already acts like an order

- Stores, power stations and builders' yards have a real need: shoppers' use, the towns' coal, the building sites.
- A factory asks the freight planner by how empty its stock is, freight gets a destination station at pickup, and a
  closed intake turns freight away, which then stays aboard.
- Missing: a factory in the middle of a chain has no need, the order is nothing the player sees or that ties cargo to
  one industry, and nothing upstream waits for it. Farms make their output and trains run their times either way.

## Attack (2026-11-16)

- A need for factories. An order needs an amount, and "processing types have no size and turn what they get"
  (agreed 2026-10-09) gives none. Two sources: what the crew can work, from the real plant sizes the job figures
  already come from, or what the factory's own customers ordered. Customer orders alone deadlock a chain under
  construction, since a farm to dairy line carries nothing until a store line exists. Proposed: a factory orders what
  its crew can work, less its stock, and cuts the order while its product sits unsold.
- Supply outruns use on purpose: bread 2 times, protein 3, coal 10. With orders, many producers have no buyer. Either
  they keep working and waste, as today, or they slow down and send crew home, which moves jobs with trade.
- Times against on-call. Lines run on times and the dispatch-on-load mode was dropped on 2026-11-13. "Not a train going
  back and forth endlessly" can keep the times: a booked freight departure with no order to carry stays parked. On-call
  vehicles would reopen that decision.
- Loads are lumpy and flows are small. A grocery sells 37 kg of bread a day and a semi brings 26 t. An order is
  therefore a reorder, a few days of need when stock runs low, and the warehouse still takes a whole load past it.
- Sharing a stop needs no picker once orders exist. The stop hands a delivery out by each taker's open order, so the
  bigger order gets the bigger share and a taker that ordered nothing gets nothing.
- Real practice for unordered cargo: a plant takes deliveries against an order and a booked slot and turns the rest
  away. Surplus goes to storage, a trader or export, or sells cheap on the spot market. In game terms: taken while
  the warehouse has room, else it stays aboard for the next stop with an open order, as a closed intake works today.

## Directions

- 1, orders shown. Every taker gets a need and an order line in its window. The stop splits a delivery by open orders
  and asks the planner for their sum. Producers and trains stay as they are. Fixes Fuenteautillos. Little of the
  active feel.
- 2, orders drive the trip (my pick). 1, and a booked freight departure runs only with an order to carry and loads
  for the orders ahead. A factory whose product sits unsold stops ordering. A producer whose store is full slows down
  and its window says no buyer. The line window lists the orders it serves. Built in slices, 1 first.
- 3, contracts. Orders are deals between a named buyer and supplier that the player's company takes on, cargo is tied
  to its deal, vehicles go on call, late deliveries pay less. Closest to real haulage, with the most new windows and a
  new matching system, and it replaces the freight planner's shares and the timed freight lines.

## Round 2: contracts (2026-11-16)

- User: the prototype has shipped, untested, so the 2027 risk is no reason against direction 3. Asked what I think of
  contracts, whether they make two industries depend on each other, and whether one big industry supplying many
  small ones still works. No page records that last idea under those words. Read here as one plant with many small
  takers, as a dairy farm's milk covers 16,000 people, about ten groceries of 1,500 shoppers.
- Contracts do bind the two ends, and through them the whole chain. A dairy nobody collects from stops ordering once
  its warehouse fills, so the milk run to it dries up, where today it runs and pays for ever. A broken line shows at
  both ends.
- Against contracts as a deals market: the player hauls and never buys or sells, so either the game strikes the deals
  and the player fills a list, or the player strikes them by building a line and the deal is the line. On-call
  vehicles undo "a round runs on times" (user, 2026-11-13). A late fee adds a money rule where the buyer running dry
  already costs. Cargo tied to a deal needs industry destinations, and cargo goes to stations.
- Worth taking from contracts: the link has names and stands. Real supply deals are standing agreements with
  call-offs, not a new order each day, which also suits lumpy loads.
- One to one pairs are brittle, and real trade is many to many: a dairy collects from dozens of farms and one plant
  fills many stores. A supplier's work is the sum of its links and a buyer leans on several.

## Direction 4, supply links (my pick now)

- A link forms by itself when a line joins a supplier's stop to a stop of a buyer with an open need for that cargo.
  It carries a rate, tonnes a day, the smaller of what the buyer still needs and what the supplier has free.
- The supplier works to the sum of its links and no more. A producer with no link stands idle: "no buyer". The buyer
  counts on its links, and its window names each one with its line.
- Lines keep their times. A booked departure with nothing linked to carry stays in the depot.
- A shared stop splits a delivery by its takers' link rates. The station window lists the links per cargo with a
  switch each, which is the picker agreed in [shared-stop-delivery.md](shared-stop-delivery.md).
- A supplier too small for its links fills them in proportion. A link marked "first" is filled whole before the
  rest, which is the larger share the user asked for.
- Fits the engine: the freight planner already hands a producer's output to stations by their wants. A link is that
  share with a name and a cap, shown in three windows.
- Unlinked cargo dropped at a stop: taken while a warehouse has room, else it stays aboard.

## Round 3: agreed and asked (user, 2026-11-16)

- Many to many is what the user aimed at from the start. No contract from A to B: while someone can fill a need,
  the links change freely. Cargo or output a lagging industry strands goes to another industry that takes it.
- So a link is a share, never a tie. It re-forms as needs change, along the lines that exist. A buyer that shuts
  frees its supplier's output for other buyers on its lines, a supplier that lags lets the buyer's other links grow,
  and freight already aboard goes on to the next stop with a taker that has room. Nothing jumps to a buyer no line
  reaches.
- Lost against deals: a promise. A link gives a supplier no hold on its buyer.
- Jobs: "i don't wanna lose jobs because of slow production". So jobs never follow trade. A producer keeps its job
  count and its crew keeps coming in, and its output is the smaller of what the crew can make and what its links
  take. My earlier pick, crews sent home, is withdrawn: with supply at 2 to 10 times use it would leave most
  producers with no jobs and empty the buses to them. A short crew still costs, since it caps what the plant can
  supply.
- Dry up: the user leans yes and asked for the consequences. Given:
  - A half chain pays for about a week, until the plant's warehouse fills (8 days of its pace), then stops. Today it
    pays for ever. First income needs a chain that ends at a store, a power station or a builders' yard. Vegetables
    and coal are one line.
  - The map's freight is capped by what towns use. The demand model's balance has supply at 1.2 to 10 times use, and
    in a map's first year only growth past the founding size needs delivery, about a third of that. So most
    producers stand idle whatever the player builds, and freight grows as towns grow. Freight money falls and
    [town-needs-money.md](town-needs-money.md) needs a new measure.
  - A break reaches the far end only after the buffers fill: a store's 7 days, a plant's 8. Trade restarts the day
    the line does.
  - Cargo stops piling at stops, since nobody makes what nobody takes, and "no buyer" marks where a line is missing.
  - A valve if freight then feels thin: a buyer that always takes surplus cheap, as a port for export. Left out until
    play asks for it.
- "First", explained: not who arrives first. A mark on a taker at a stop, in the station window beside its switch.
  When a delivery cannot fill every taker, the marked one gets its whole need and the rest share what is left. A 40 t
  train where the dairy and the bugo farm each need 30 t: 20 and 20 unmarked, 30 and 10 with the dairy first.
  Suppliers still change freely, since the mark sits on the taker and names no supplier.

## Round 4: drying up agreed (user, 2026-11-16)

- User: towns capping the freight is how the real world works. The last industry in a chain takes the consequence,
  and vehicles hauling finished goods should take surplus on to other towns. Not a new problem: village stores
  already fill in under two days while the vegetable trucks keep shuttling. Rebalancing may follow.
- So drying up is agreed, and it comes last. When a town needs less: first the plant's output spreads to the other
  stores its lines reach, and freight aboard rides on to the next town. Then, with every store in reach full, the
  product sits and the last plant asks for less. Then its suppliers find another buyer on their lines or slow down.
  More freight comes from reaching more towns.
- The village case is the same thing at the store end, and step 3 settles it. A store for 500 shoppers uses 200 kg of
  vegetables a day and holds 1.4 t, so one 5 t truck fills three such stores for a week, and its other booked
  departures stay in the depot.
- Where a plant's need comes from, changed (my default): what its buyers take, turned back into input, plus keeping a
  base stock in its warehouse. Plants keep no size (agreed 2026-10-09). "What its crew can work" from round 1 goes,
  since a half chain drying up is now wanted and no longer a deadlock to avoid. A short crew works the stock slower,
  so the stock fills and the plant asks for less.
- The "first" mark, my opinion on the user's ask: leave it out. The unwanted bugo farm is the switch. A taker whose
  product nobody hauls fills up and stops asking by itself, so its neighbour gets the whole delivery, which is
  direction C of [shared-stop-delivery.md](shared-stop-delivery.md) for free. What is left is two selling plants, a
  short supply and a favourite, answered by the switch or by linking more suppliers. No percent shares: needs already
  size the split. The row can take a mark later if play asks.
- Station window, the row for a cargo several takers share:
  "Soybeans go to  [x] Central lechera 3.2 t a day  [ ] Granja de bugos, switched off", and a taker that stopped
  asking reads "0 t a day, bugos unsold".

## Agreed (user, 2026-11-16)

- Supply links as in rounds 2 to 4: many to many, links change freely, jobs never follow trade, drying up comes after
  spreading, lines keep their times.
- A plant's need is what its buyers take, turned back into input, plus a base stock. Plants keep no size.
- No "first" mark and no percent shares. A taker at a stop is on or off.

## Build order

- 1: every taker gets a need, shown with what covers it. A shared stop splits by need, with the switch.
- 2: producers work to their links and no more, plants stop ordering while product sits unsold.
- 3: booked departures with nothing linked stay in the depot, and the line window lists what each one carries.

## Step 1, the rules to build

Nothing dries up yet: warehouses, intakes and producers stay as they are.

- Sold. Each industry keeps, per product, what takers accepted of it today and a daily average that moves as the
  delivery pace does. A delivery counts when an industry, a store or houses accept it, to the product's source
  industry. Refused freight counts for nothing. Saved.
- Need of an input a peep day, for a factory that keeps stock: flow plus refill.
  - Flow: what its products sold, less what its other inputs' delivery pace already makes of them, turned back into
    this input by its ratio. With several products, the largest. So either input of a dairy shows the whole need
    until the other covers it.
  - Refill: what the stock lacks of the base stock, the base pace times the warehouse days, spread over those days.
    An empty plant nobody buys from asks the base pace, and nothing once it holds the base stock.
  - A power station's need is what its towns wanted at the last pass. A store's is its shoppers' use a day. An
    industry whose set runs its own production has none.
- Delivery at a stop, one rule. JGR's delivery mode setting leaves the settings window and is no longer read.
  1. Each store takes up to 2 peep days of its own shoppers' use, as today.
  2. The rest splits among the takers with room in proportion to their needs, none past its room. What a full taker
     cannot hold goes round again.
  3. What is left splits evenly among the takers with room. With no needs at all this is the whole split.
- The station's ask to the freight planner is the sum of its takers' wants, capped at what the figure holds. A store
  that is only topping up counts when no other taker does. A stop with every taker off asks the least.
- Industry window: an input line adds what arrives against the need, "Soybeans: 0.4 of 6 tonnes in stock, gets 1.1 of
  3.2 t a day". With no need, "gets 1.1 t a day, none needed". "not accepting" and "others wait for it" still win.
- The switch. A station keeps, per cargo and taker, on or off. Off takers get nothing from that stop: delivery, room
  and the ask all skip them. Every taker off: the freight stays aboard. A taker founded later starts on, and a removed
  industry's switches go with it. Changed by a command, the station's owner only. Saved.
- Station window: under Accepts, each cargo two or more industries in reach take gets a row per taker with a checkbox,
  the taker's name and its need, "Soybeans go to  [x] Central lechera 3.2 t a day", and an off taker reads "switched
  off". The industry window's input line then reads "switched off at <stop>".
- Checks: on the Fuenteautillos save ([shared-stop-delivery.md](shared-stop-delivery.md)), soybeans fed at station 24
  split between the bugo farm and the dairy, by need once the dairy sells, and all to one with the other off.
- Built 2026-11-16 (jgrpp 0c32e21219 sold, need, delivery and the ask; 5284a183c4 the switch), measured on the
  Fuenteautillos save with 100 t of soybeans fed at station 24:
  - Neither selling: 50 t each, both needing 68 t a day (refill only). The ask fell from 64 to 58.
  - The dairy selling 300 t of dairy products a day: needs 61.75 and 361.75 t, split 14.6 t to the farm, 85.4 t to the dairy.
  - The farm off: all 100 t to the dairy, ask 24. Both off: nothing taken, ask 2. The farm full: all to the dairy.
  - 3,000 t fed: 1,086.9 t taken, both full. Every need zero with room: 50 t each.
  - 60 t in packets of 100 to 500 kg, as unloading delivers: 9.9 t to the farm, 50.1 t to the dairy, near the 14.6 to
    85.4 of the needs, where the largest fraction sent every single unit to the dairy.
  - A reload keeps the switch and the dairy's sales. A switched off taker that closes loses its switch.
  - Sync test, 4 months: switches on and off and small feeds, server and client match. Regress 16 months on the
    merged commit: sync, play and bench pass, the bench 7.5 s against stock JGR's 3.3 s.
  - Real sales on ai4sets at day length 76 over 2 months: a farm sold 6.6 t of grain and 4.0 t of soybeans a day, a mine
    233.1 t of iron ore.
  - No stop on either save has three takers of one freight, so the split was run outside the game: 2,000,000 random
    deliveries among 3 to 6 takers, none past a taker's room, a taker with no weight got nothing, every total exact.
    Single units among weights 1, 2 and 5 came up 12.5%, 24.9% and 62.6% of the time.
  - A stop with two hungry takers asks up to 64, past the 32 an older load check allowed, so a save written a few
    months in failed to load (found by the AI session). Fixed in jgrpp 673cec71a8: the check rejects only a want of 0.
    On the Fuenteautillos save, 4 months of play, then a load, and a server and client started from that save for 3
    months, all pass. Regress 16 months on 673cec71a8 passes.
  - Houses taking a freight beside an industry at one stop keep the old rule, by the code and on neither save: the
    industries take first, up to their room, and the town takes the rest.
