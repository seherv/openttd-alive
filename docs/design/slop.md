# Slop

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Raised by the user on 2026-12-15: bugo farms took soybeans, which people can eat, so the chain went in a circle. Of
three ways (keep it, feed bugos leftovers, add tofu) the user picked leftovers and named the cargo slop.

## Decided

- Slop (`SLOP`, cargo 32) is bran, whey and soy pulp. Bakeries and dairies make 0.25 t of it for each tonne they work,
  beside the bread or dairy.
- Bugo farms take slop or grain, either alone, at 600 kg of bugos a tonne as before. They take no soybeans, which now go
  to the dairy only.
- Slop is a by-product: it comes out as the main product is made, and its buyers never make a plant work more. A hungry
  bugo farm gets no bread baked that no shop asked for.
- Slop nobody collects never slows the bread. With no stop taking it, two days of it wait in the plant and the rest is
  thrown out. At a stop that takes slop it piles up like any cargo, and the stop's rating trims the pile.
- Defaults unless the user objects: a tonne pays half of what grain pays, as sand does. It rides tipper trucks, hopper
  wagons and dry bulk ships at grain's load, keeps 14 stock days and does not spoil. Its icon is the FIRS molasses
  drop, its load in a hopper or push convoy an olive mash and its colour on charts olive.
- Fish farms take slop or grain too, either alone, at 1.2 t of feed a tonne of fish as before (user, 2026-12-16).
- Greenhouses make none.
- Bakeries and dairies now trade with bugo farms and fish farms, so the game founds neither within 2 tiles of the other
  (`IndustryTradesWithType`). A site a company picks is free.

## Amounts

- A middle bakery works 6 t a day at full and gives 1.5 t of slop, a middle dairy 5 t and 1.25 t. A middle bugo farm
  eats 4 t a day at full. So it takes about three busy plants to fill one, and grain covers what is missing.
- A fish farm eats 3.6 t a day at its table rate of 3 t of fish, about as much as a middle bugo farm.
- A fish farm's slop comes off a bakery's or dairy's output before bugo farms share the rest, as its grain does, since
  its burn is a need and a plant's limit is only a ceiling.
- A farm that gets both asks each for at least half its feed, the even share every any-input plant gives its inputs
  ([demand-rule-blueprint.md](demand-rule-blueprint.md) Parts). So beside a steady grain line about half of those three
  plants' slop is spare.
- Money: slop replaces grain, tonne for tonne, at half the pay and usually over a shorter way, since bakeries, dairies
  and bugo farms all stand near towns. It adds a quarter to what a plant ships at most. So it neither prints money nor
  eats it.

## Blueprint

The engine asks each product's buyers what they need, and a plant orders inputs for the product asked the most
([demand-rule-blueprint.md](demand-rule-blueprint.md)). At 0.25 t a tonne, 1 t of slop asked orders 4 t of grain. So
slop needs a rule of its own, read wherever a product sets a plant's pace.

### Cases

Axes: what the main product is asked, what slop is asked, whether a stop takes slop, which inputs arrive, and who reads
the product. `peeps_demand test` runs the B rows.

| Row | Case | Expected |
|-----|------|----------|
| B1 | Bakery asked 2 t of bread, and slop past a quarter of it | grain flow 2 t, as with no slop asked |
| B2 | Bakery asked slop and no bread | grain flow 0, room 0, intake closed, crew idle, the window's grain line names the shops that want bread, not the farms that want slop |
| B3 | Bread asked at half the limit, slop fully asked | the crew works half |
| B4 | Bread asked at the limit, slop with no stop, no buyer or no need | the crew works all, not held back by slop |
| B5 | Dairy on milk only, on beans only, on both | slop is a quarter of what was worked each time |
| B6 | Bakery asked 1 t of bread, grain for 6 t in reach | slop's key and capacity 0.25 t, so the planner never promises a bugo farm more slop than that |
| B7 | Bugo farm getting only slop, under half its need | slop asks all 4 t, grain the 2.5 t that 1.5 t of slop leaves |
| B7b | Bugo farm getting 3 t of slop of its 4 t | grain asks 2 t, its even share |
| B8 | Bugo farm getting only grain | as today |
| B9 | First hour of a new plant, before a rate pass | it works all it holds, slop's key is 0 for that hour |
| B10 | Refinery asked chemicals only | oil still ordered for them (C8), chemicals are no by-product |
| B11 | Slop uncollected for days, no stop | the store stops at two days of full output, bread goes on behind a full one |
| B11b | A stop takes slop that no farm needs, or too few trucks come | slop piles at the stop and its rating trims it, as a refinery's chemicals do, bread goes on |
| B12 | Save from before slop | its bakeries make none, and its bugo farms and fish farms run on grain only: bugo farms still list beans, but no stop unloads beans there any more, and a stop by either farm pays for slop it never gets |
| B13 | Every hull, wagon and truck that carries beans | carries slop too. Each set's capacity switch gives it grain's load |
| B14 | Fish farm getting 30% of its feed as slop | slop asks all the feed, grain the 70% that is left |
| B15 | Fish farm getting 75% of its feed as slop | grain asks half, its even share |
| B16 | Fish farm holding grain, slop, or both | its pens eat the same tonnes each time, and both feeds share them. When slop runs out, or comes in drops smaller than its share, grain makes up the rest in the same hour |
| B17 | Fish farm holding only slop, then neither feed | all its fish on slop, half its fish on neither |

Left out: a plant that makes only a by-product, and an input that feeds only a by-product. No set has either, and C27
already asks that each input feeds every product.

### Parts

- Industry set: the cargo, its strings and icon, and the recipes. The main product comes first in each recipe, since the
  engine names a plant type by its first product.
- By-product rule (`jgrpp/src/peeps/peep_crew.cpp`, `IsPeepByproduct(cargo)`): a label list beside the stock day lists.
- Fish feed (`SupplyBurnFlow` and `BurnFishFeed`): a fish farm is no plant, since its fish comes at a rate and its feed
  is burned beside it. The two feeds share that one burn.
- Vehicle sets: the road set's dry bulk list `TIPPER` is the one list the train and ship sets read. Each adds its drawn
  load.

### Joins

| Join | Owner | Why both sides agree |
|------|-------|----------------------|
| Asked to grain order | `PlantFlow` | leaves by-products out, and need, room, want, intake, low stock and the work split all read it |
| Asked to work pace | `WorkShare` | leaves by-products out, so only the main product's rate holds the crew |
| Bread made to slop made | the recipe | the same worked tonnes turn into both |
| Slop made to what the bugo farm can make | `PeepProductKeyFigures` | a by-product's capacity is what its plant's main product is asked, turned by the two ratios |
| Held back to growth | the split | a by-product is never held back, so growth, shrinking and closing read the main product |
| Buyers line | `FedProductLink` | leaves by-products out |
| Slop line in the window | `PeepIndustryLink` | linked and unset show what it made, never "x of y". No stop, no buyer and no need read as for any product, with what is ready to load |
| Plant check | `FeedsAsked` | leaves by-products out, as the flow it checks does |
| Fish feed asked to fish feed eaten | `StockShare` | the pens eat each feed in stock by the flow it is asked at, the rule a plant's work already follows |
| Cargo to vehicles | `TIPPER` | the generators read the cargo's weight and multiplier from the industry set |

### Data

- States of a by-product slot: unset, no stop, no buyer, no need, linked (5). Values: `PeepLinkRate::state` (5).
- Slop's capacity needs the main product's asked and both ratios. The asked is last hour's, as a plant's key already
  reads last hour's stock. Bread's asked reads nothing from slop, so no loop forms.
- Nothing new is saved.

### Invariants

- A plant's flow, room and work share do not change when only a by-product's asked changes: rows B1 to B4.
- Slop's asked is at most a quarter of what the main product was asked an hour ago: B6, and B10 holds the list it rests
  on. The saved pair can differ for the hour after bread's demand moves, so `peeps_check` does not compare them.
- Each input feeds each product another input feeds: C27.
- A fish farm eats 1.2 t of feed a tonne of fish, whatever the mix: B16.

### Skeleton

The rule and the B rows in the engine, the cargo with its recipes, then the three generators. Rows B1 to B11 and B13
print `ok`, never `skip`. Then a standing save rebuilt with the new sets, since the old one's plants predate slop, and a
`peeps_cargoline SLOP` from a bakery to a bugo farm on it, since PeepsAI always prefers an arable farm.
