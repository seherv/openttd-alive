# Industry size at a glance

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

How a player tells a big industry from a small one of the same type. Raised by the user on 2026-12-01: a small
greenhouse may feed two towns and a big one three cities, and nothing on the map says which is which. The user would
rather not draw new art for it now. Agreed 2026-12-01 (user): A, the site is the size.

## Today

- At founding each product's rate is drawn between half and 1.5 times its type's table rate (stock, for any economy
  but the original one, `DoCreateNewIndustry` in `src/industry_cmd.cpp`). Then it grows or shrinks at the monthly
  production change while it sells all it can make ([linked-production.md](linked-production.md) Growth and closing).
  Two greenhouses can start 3 times apart and drift further.
- The layout is drawn at random and says nothing about output. Most types carry several FIRS layouts of different
  sizes: a coal mine 6 to 12 tiles, a bakery 4 to 8, a forest 12 to 21. The greenhouse had one, of 4 tiles.
- Only text tells them apart: the industry window, and JGRPP's hover tooltip, on by default with the name and output.

## Directions

- A, the site is the size (pick). The starting rate follows the layout's tile count, the smallest layout of a type at
  half its table rate and the largest at 1.5 times, in place of the random draw. A big mine looks big, and the small
  map shows it too, since it draws each industry tile. The greenhouse gains a small, a middle and a large layout
  arranged from its own tunnel and shed tiles, so no new art.
  - Growth stays, so over decades a small site can outgrow a big one. The site shows the size it started at.
  - Cost: small. The engine sets the starting rate from the layout, and the set gains greenhouse layouts.
- B, a size mark in the view. One to three small pips drawn on the industry's top tile by output, drawn by the game
  and always current. Adds marks to every industry on the map, and needs a UI pass. Cost: medium.
- Later, not now: an industry that grows adds tiles round its site, as farms plant fields, so its size keeps up with
  its output. Needs free land and new code for adding industry tiles.

## Decided

- A (user, 2026-12-01). The starting rate of each product follows the layout's tile count, in a straight line from
  half the table rate at the type's smallest layout to 1.5 times at its largest, in place of the random draw.
- A type whose layouts all have one tile count keeps stock's random draw (default picked 2026-12-01). These are the
  arable, mixed, dairy and cotton farms, the iron ore mine, the sand pit, the fish farm, the sand bank and the offshore
  platform. At the table rate they would all start alike, so their size waits on their own call (open below).
- Processing types (bakery, refinery, steel mill and the rest) have no table rate. They make from what is delivered, so
  their site size never sets their output.
- 13 types left these rules on 2026-12-03 for three sizes each, with a share set by the size
  ([industry-giants.md](industry-giants.md)): the factories above and most mines and farms. The rest, among them the
  greenhouse, the forest and the bakery, still follow this page.
- The greenhouse has a small layout of 2 tiles (the shed and one tunnel row), a middle of 4 and a large of 6, from its
  own tiles, signed off on a mockup sheet (user, 2026-12-02).

## Built

- Engine: `LayoutRateFactor` in `src/industry_cmd.cpp`, used by `DoCreateNewIndustry`. Water check tiles of a layout
  do not count. `peeps_inds <cargo> made` prints each maker's rate and tile count.
- Set: `GREENHOUSE_LAYOUTS` in `industryset/src/greenhouse.pnml`.
- Check, a fresh 512 map from seed 7: its 9 greenhouses came in all three sizes, the 2-tile ones at 8 a month, the
  4-tile ones at 16 and the 6-tile ones at 24, for a table rate of 16.

## Open

- One-size types. Farms show their size by their fields (user, 2026-12-02), on their own page
  [farm-fields.md](farm-fields.md), where building over a field is open. The sand pit and the other one-size types
  keep the random draw, and the iron ore mine has its three sizes ([industry-giants.md](industry-giants.md)).
