# Corridor deal (2026-11-13)

City transit C ([../design/city-transit.md](../design/city-transit.md)): the player pays a town to clear a corridor
through it. The town builds new homes for the people in the way first, then clears each house in the corridor as its
people move out, with no rating debt (Displaced residents in
[../design/local-authority.md](../design/local-authority.md)). The cleared tiles stay free for the company that paid.
Bulldozing stays the fast way, with container homes and the debt.

Picked: D, the Buy land tool (below). Every direction shared these parts, and D keeps them:
- While dragging, a tooltip at the cursor names the town, the homes and people in the way, the price and about how long
  the town needs. Nothing else opens.
- On the map the corridor gets a dashed outline in the company colour. A house whose people moved out turns grey, as an
  empty home does, then comes down. A cleared tile is bare ground the town never builds on.
- The town window gets one row while a deal runs: "Corridor for Aberfield Transport: 9 of 24 homes cleared", or the
  cause when it stalls: "Corridor waits: town not growing".

```
 tooltip while dragging            the map while the town clears it

 Corridor through Pradingtown      h  h  h  h  h  h  h  h
 24 homes, 310 people              ┌ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┐   dashed, company colour
 €1,240,000, about 5 months        │ h  g  ░  ░  ░  g  h │   g grey, people gone
                                   └ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┘   ░ cleared, kept for you
                                   h  h  h  h  h  h  h  h
```

## Directions

- A, a track-shaped plan (my pick). A Plan corridor button in the rail toolbar, beside the tunnel tool. It drags like
  track: straight or diagonal, 1 tile wide, 2 with Ctrl for double track. Release buys it, as laying track does. A
  second drag in the same town adds to the corridor. The plan is the line the player will lay, and the tool sits where
  rail gets built.
- B, buy land by area. A Buy land button in the landscaping toolbar drags a rectangle, as the clear area tool does. The
  same tool could later sell a station patch (the Land deals deal). A rectangle buys more than a diagonal or a bend
  needs.
- C, from the local authority window. Its action list gains Buy a corridor, which starts the drag. The window then
  shows the offer with an Accept button and keeps the progress row. Every deal sits in one window, away from the map.

## The Buy land tool already does half (user, 2026-11-13)

The user asked whether this is the Buy land tool. It is, for open ground:
- The landscaping toolbar's Buy land (hotkey U) drags a rectangle, or a diagonal one with Ctrl
  (`terraform_gui.cpp` `DDSP_BUY_LAND`, `CmdPurchaseLandArea`). JGRPP's `purchase_land_permitted` defaults to 2, area
  buying, under a rate limit.
- An owned land tile is an object (`OBJECT_OWNED_LAND`), so a town never builds a house or street on it. A company that
  buys its corridor before the town grows already keeps it, for a few euros a tile.
- On a house tile Buy land refuses with "building must be demolished first": the command carries the `Auto` flag, and
  `ClearTile_Town` refuses every house under it, so the player bulldozes first.

What's new in the deal is only the slow, clean way through houses.

- D, Buy land on a house (user picked, replaces A to C). The same tool and drag. On bare tiles it buys at once, as it does
  today. On house tiles it no longer refuses. The company pays now, and each house becomes an order to the town: rehouse
  its people first, then clear it into owned land, with no rating loss or debt. The bulldozer stays the fast way. No new
  button, and buying ahead of the town stays the cheap way in, which rewards a company that plans early.

## Decided (user, 2026-11-13)

- D: "yeah D sounds better ... go ahead, this becomes much simpler". It builds after the displaced residents, whose
  rehousing it reuses.
- Cancelling keeps my default: the town window row cancels, refunding the homes not yet cleared, and a cleared tile
  stays the company's.
- The bulldozer still clears a house. Raised (user): forbid it, so a drag over a whole town clears only roads, then
  dropped, since the user clears 2 or 3 houses a town for bus stops and wants no ceremony for that.

## Built (2026-11-13)

- `peeps/peep_corridor.cpp`. Buy land on a house tile (`CmdBuildObject` owned land) calls `BuyPeepCorridorHouse`, so
  the drag, `purchase_land_permitted` and the rate limits stay as they were, a house tile counting as a tile bought.
- Price, paid at once: the house's clear cost once plus the land per tile bought, €675 for a 1x1 home on the standing
  save. A home costs no rating and is never refused over rating. A house the bulldozer refuses (a set's indestructible
  house, or one with the set's protected flag when an AI buys), a container home and a house another company already ordered
  are refused.
- A house with residents joins its town's order for that company. They keep their jobs, the town grows 4 times as
  fast, and each new home fills from the containers first, then from corridor houses, longest ordered first. An empty
  home, or a house still being built, clears at once.
- A finished building with jobs and nobody living in it (`IsPeepCorridorWorkplace`), a shop with homes the needs loop
  emptied too, is bulldozed: the hook clears it with the bulldozer's flags, so its clear cost and its jobs go as the
  bulldozer's, plus the land, and costs no rating at any rating, as with the bulldozer
  ([local-authority.md](../design/local-authority.md)). Nobody gets rehoused there, so the deal gives nothing.
- An emptied house turns grey (`IsPeepCorridorGrey`), and after 2 peep days the town clears it with no rating change or
  debt. The bought tiles become the company's owned land and its other tiles go bare. The town never renews, replaces
  or builds on an ordered house, a statue skips it, and a set's own destruction callback waits for the order.
- A house with any tile in the drag goes whole. Our sets have no home bigger than a tile, so a bigger building is a
  workplace or hotel, bulldozed: on the standing save a 2x2 office with its north tile dragged cost €1,471, the
  bulldozer's €1,171 plus €300 of land, and that tile became owned land while the other 3 went bare. A human company
  buys it at any rating and keeps its rating.
- A drag over two towns gives one order per town. Each estimate comes from `EstimatePeepCorridor`, which the tooltip
  and the test console share. Open tiles and workplaces are priced through the command test with the player's flags,
  since trees, rough land and each building cost their own, and count on the other land line. It counts no more tiles
  than the company's land limit lets it buy. A drag over homes with residents, a 2x2 office and bare land estimated
  €7,685 and charged €7,685. The tooltip reruns it only for a new area or a new game day.
- Bulldozing an ordered house: another company ends that item, refunds the payer and takes the usual displaced debt.
  The payer's bulldozer is a plain bulldoze with no refund.
- Cancel (`CmdCancelCorridor`): the payer clicks its town window row, and a confirm names the refund. Uncleared homes
  are refunded at their price and their residents stay. Cleared tiles stay the company's. A company that goes away
  loses its orders with no refund, and a merger hands them to the buyer.
- On the map: a dashed outline in the company colour round the ordered houses and the order's cleared tiles, drawn
  at every zoom short of the map view (`ViewportDrawCorridors`). The drag tooltip gives a line per town (homes, people, price, about how
  many months, or that it waits), one for houses cleared at once, and one for other land. The town window has a row per
  order, with the payer's cancel tooltip.
- About how long: the town's growth for those people at 4 times speed, plus one house build (about 83 days) and the grey
  days. On the standing save town 17, fed, rehoused 180 people and cleared 8 houses in about 3.7 months, against an
  estimate of 4. A town past its founding size short of builders' materials takes longer, as its site cap holds builds back.
- Saved in `PEEP` ([../peeps-save.md](../peeps-save.md)). Test command `peeps_corridor`
  ([../test-commands.md](../test-commands.md)).

## Bulldozer drag keeps buildings (user, 2026-11-14)

- My proposal, picked ("yes good idea"): a bulldozer drag skips houses, and a click on one house clears it. A drag over
  a town then never takes a house by accident, one house stays one click, and Buy land clears many.
- Built: `CmdClearArea` skips house tiles and store tiles when the area is more than one tile, so a drag clears a town's
  streets and leaves its buildings. A click on any tile of a building still demolishes all of it. Stores count, since
  players remove them as houses come down. The magic bulldozer cheat and the scenario editor drag through everything.
- A drag over buildings alone is refused with "a drag leaves houses and shops standing, click one to demolish it". The
  bulldozer button's tooltip says the same.
