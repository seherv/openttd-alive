# Where rides are missed (2026-11-19)

The Problems window ([problems-window.md](problems-window.md)) owns the layer since 2026-12-16: it picks what the map
marks, and the legend, its size toggle and the cause rows that pinned the layer are gone. How the marks look below still
holds, and so does how a miss keeps its place. The rest is how the layer got there.

The user (2026-11-19): the Needs window's rows say "435 rides skipped, no route across Bobridge" but not which homes,
which jobs or which stops, so a player whose coverage view looks complete has nothing to act on.

## Why the rows said so little

- A miss was stored by home town, ride kind, reason and the town it names (`PeepMissKey` in `peep_world.h`). No home,
  job or stop was kept, so no window said more than a town.
- The coverage view (docs/ui/coverage-view.md) shows what each stop reaches, never whether a planned ride joins two
  stops. A "no route" or "no ride back" miss between two covered stops cannot show there.
- A likely source in a covered town: a peep takes a house or store job anywhere the link graph joins its home stops
  to (`FindNetworkJob`, since the plan only routes pairs peeps already commute between), but sets off only with a
  planned ride both ways. A job one unplanned transfer away, or across a one-way loop, is taken, skipped for 5 days,
  quit, and another like it taken.
- The figure counts rides, 2 per skipped commute, and halves every 2 peep days. 435 is about 220 skipped commutes
  in that window, not 435 people.

## Picked: a map layer of missed pairs (user, 2026-11-19)

Offered: name the pair in the row, a map layer, a pair list in the Needs window. The user picked the map layer.
Details are my defaults, marked (default), to judge on the first screenshot.

- Each ride miss keeps the stop it would leave from and the stop it wanted, or the tile at an end with no stop. A
  miss at one place (stranded, fell through, crash, a store out of stock, beds full) keeps that place. (default)
- A cause row names the worst pair of its reason when the pair fits the row, "120 rides skipped, no route Bobridge
  North to Bobridge Docks", else reads as before. (default)
- A click on a cause row that shows a cause, in the town window or the Needs window, pins the layer for that town
  and the row's ride kinds. A second click, Esc or closing the window unpins it. (default)
- The layer draws a straight line from stop to stop, as the link graph overlay does, 3 widths by count, and a ring
  sized by count at a one-place miss. A reason that means what a coverage mark means takes its colour (no stop near
  home is the coverage view's unserved red), the others take colours the coverage view does not use. It draws beside
  a pinned coverage view. (default)
- Hovering a line names its count, ride kind, reason, both stops and up to 3 lines that stop at each end. (default)

## Built (2026-11-19, jgrpp b51da571ad)

- Each miss keeps its two ends or its one place (`PeepMissPlace` in `peep.h`): a stop, else the 4x4 block of the
  tile, so peeps a few tiles apart share an entry. A no route miss keeps the stops it tried, a no ride back miss
  the back leg's stops, alight to board. When the start's stop is the only one at the far end too, the far end keeps
  its block, since no ride runs from a stop to itself. A removed station's misses move to the block of its sign.
- A reason's places fade together and are forgotten together once their sum is under a sixteenth of a ride, so a
  reason stays on its row as long as it did when it was one entry. The store held 7,000 to 13,000 entries over
  1,280 reasons on the standing save in a 3 month run, against 1,280 entries before. Want of a home stop is about two thirds of them.
- The worst pair shows only for no route and no ride back, and only when both ends are stops. It counts the pair's
  own rides, so "120 rides skipped" is fewer than the row read without the pair.
- A click on a cause row with a cause pins the layer, drawn in white while pinned. The town window's two rows pin
  their whole group, the Needs window's kind rows one kind each. Esc unpins before it drops a tool in hand.
- Marks come in 3 sizes: under 8 rides, 8 to 39, 40 and up. Their look is in Look and legend built below.
- No stop near home and no stop at the far end keep and draw only the block that wants a stop. Lines
  from every home block to each job drew a star over a big town that hid the blocks to serve, and the other end
  multiplied the entries by each home block's destinations.
- The layer draws at most the 32 lines with the most misses, since a big town's hundred thin pairs hid its worst.
  Ties break by key order, as misses come in whole rides and many pairs tie. Blocks are not capped, as each sits on
  its own block. A pair whose ends meet draws as a diamond and takes no place in the 32.
- The layer leaves out a mark under one ride, so faded tails draw nothing. It repaints only the marks that came,
  went or changed, in the viewports alone.
- A pinned row stays clickable after its cause clears, so a second click still unpins it.

## Look and filters (picked 2026-11-20)

The user on the first screenshot: ugly but a start, the idea is good. It needs filters, and the lines and rings need
to look better. What made it ugly:

- Lines 2 to 6 pixels wide in neon yellow, red and pink, with no mark at either end, crossing the whole view.
- A ring at every block that wants a stop: a 16-sided ellipse the same size everywhere, floating like confetti and
  matching no tile edge.
- No legend, so the colours mean nothing until you hover.

Offered, mocked over a clean shot of Puerto de la Merced with the same marks in each:

- A, link graph look: straight lines 1 to 3 pixels wide with a dark edge and a square at each stop, as the cargo flow
  overlay draws. Blocks that want a stop get one dashed outline round them, as council targets and corridors do.
- B, arcs: each line bows to the right of travel and tapers from start to end, so its direction reads and a pair's two
  ways part. Blocks get a light tint with one edge, as the coverage view tints a house.
- C, stops first: a count tag under each stop sign and B's tinted blocks. A stop's arcs show only on hover or click.

All three: softer colours, the layer drawn under signs, and a one-place miss (stock, beds) as a flat tile mark.
Picked (user, 2026-11-20): B, plus one thing from C. Every arc shows, and pointing at a stop draws its arcs in full
colour over the rest, which dim. No count tags, since the legend window gives the counts.

Filters picked (user, 2026-11-19): a legend window that opens with the pin, set to the pinning row's reason and kinds,
and closing it unpins. It has a toggle per reason with its colour and count, the ride kinds, the smallest size to
show (any, 8+, 40+, doubling as the width legend), and only my stops (lines touching your company's stops, plus
every block that wants a stop).

## Look and legend built (2026-11-20, jgrpp c8ccba9e3c)

- A line is an arc bowed right of travel by 0.16 of its length, so a pair's two ways part. It tapers from 3, 5 or 7
  pixels wide at its start, by size, to 1 at its tip, over a black edge, with a white square on black at each end.
- A block that wants a stop gets a tint of its colour, about 8%, 18% or 32% by size, so a town's few big blocks stand
  out from its hundreds of small ones. Its size sums the rides of people living there and wanting to go there. Its
  edge is in its colour alone, since black edges drew a dark grid over a whole town. The tint leaves out water tiles,
  so a block at the shore stops there.
- A one-place miss (stock, beds) is a flat tile diamond with a 35% tint and an edge over black.
- Colours, softer than before: no stop near home and no home stop red, no route amber, no ride back pink, no ride at
  shift times violet, ride too long or too late green, fell through, stranded and crash blue, stock and beds cream.
  The 8bpp blitter leaves the tints out and draws a dimmed arc as a checker.
- The layer draws under signs. Pointing at a stop's tile, its sign or an arc's end square, in the main view or an
  extra one, draws that stop's arcs in full colour over the rest, which dim to a 35% tint.
- The legend opens with the pin, beside the window that pinned it, right then left, and closing it unpins. Esc and a
  second click on the row unpin and close it. A pin from another window reopens it beside that one.
- It holds a toggle per reason group with its colour and rides, the 8 ride kinds in a needs row and a wishes row,
  the smallest size (any, 8+, 40+, each with a bar as wide as an arc of that size starts) and only my stops, which a
  spectator cannot press. A pressed toggle shows its label in white, as the graph legend does.
- A pin sets the reasons to the row's top cause group, or all when the row names none, and the kinds to the row's.
  Size and only my stops last the session.
- The filters run before the cut to 32 lines, so a hidden reason lets the next lines in. A count is the rides of the
  shown kinds whatever the size and only my stops. Misses with no place on the map count and misses naming no town
  do not, as in the cause rows.
- The legend reads the store every 100 frames, in place of the windows that pinned it.

## Later: where a town's people want to go (open)

The user (2026-11-19) liked the pair list as a destination view. My take: show it on the map as desire lines, every
trip a town's people want with its met and missed parts, so the missed layer is its first half. A window with an
abstract graph loses the geography a player fixes it with. To shape once the missed layer is in play.

It takes over the Needs window's planned employment and tourism rows (user, 2026-11-19): where a town's people work,
which the industry window shows only from the industry's side, and where its visitors come from, with what draws them
(each sight's pull and the interest word of mouth builds in each town). As rows they would give a figure with no place.
