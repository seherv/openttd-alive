# Diagonal roads, junctions

Step 4 of [diagonal-roads.md](diagonal-roads.md). The code is in [roads-diagonal-junctions.md](../roads-diagonal-junctions.md).

## Decisions (2026-11-19)

- Every junction on a diagonal sits on a joint, the edge midpoint where a piece ends, so its box spans two tiles. A
  straight meets a diagonal at 45°: an X straight only at a NE or SW joint, a Y straight only at a NW or SE joint. On
  screen that is 26.6° against a level diagonal, a long thin gore, and 63.4° against an upright one.
- Kinds: a straight ending on a diagonal (a 45° side street), a diagonal ending on a straight, a straight crossing a
  diagonal, two diagonals crossing at 90°, and a diagonal T. The last two need a V tile, two pieces meeting at one
  edge, which step 1 refuses.
- A 90° side street comes with the V tile: the street's last tile holds a piece square to the run, and its far end
  bends into the straight as a spread bend does. It moves the street half a tile over and fits only a T, so crossings
  stay at 45°. A straight laid into a diagonal makes the 45° side street.
- A drag never leaves a dead end half a tile long (user, 2026-12-01, after a drag begun on a street's last tile left
  a stub pointing into a house): a diagonal drag over 2 or more tiles leaves its first or last tile alone when that
  tile's road already meets the run and nothing meets the piece's other end. The run's next piece then bends into
  that road. A street that stops half a tile short of the run gets its missing half instead of the piece. A
  stub left another way is a dead piece, which the game takes up (Dead pieces). While one waits it draws as a short
  squared nub with its own kerb, on both tiles of the joint.
- A road dragged as a straight then a diagonal is one road with a bend, whichever half of the straight's last tile
  the diagonal starts on (user, 2026-12-13: "by the road rules it should be a clean bend"). The half nearer the open
  end is the case above. On the half nearer where the road comes in, the drag's piece takes the place of the
  straight's last tile, so the road bends one tile sooner and no fork with a one-tile spur is left. The same holds
  where the drag ends on the first tile of a road that leads away.
  - It holds on the company's own road, a town's street and road nobody owns, free of a rating loss (user,
    2026-12-13: "your second suggestion for streets in towns also is agood one"). Another company's road keeps its
    shape and takes the junction.
  - The piece keeps a one-way straight's way. The bend costs one road bit where the last tile held half a tile of
    road, and nothing where it held a whole tile.
  - Where the drag then stops on the very next tile and no road there meets the bend, the last tile gets its
    straight back, so no bend is left leading nowhere. Tram track there is not road.
  - The old junction rule still runs where a bend cannot stand: the last tile is on a slope, it is the one-tile
    side street of a diagonal junction, or it is one-way with a dual carriageway before it or made beside it.
  - A one-way drag leaves a town's street two-way, as a one-way straight drag does.
  - A diagonal that starts in the middle of a road still makes a junction. So does a one-tile click, which is how
    towns and world generation lay their pieces.
- Markings follow stock junctions: a crossing's box has no dashes, a T's through road keeps its dashes across the
  mouth, and the box keeps a straight's tone, light only along each road's centre (user, 2026-12-01: the stock
  crossroads' light middle over a whole box read as pasty wear).
- Corner looks shown, as fillet radii in map units for the 90°, 45° and 135° corners: A tight, 1.5 each, stock-sized
  corners and a pointed gore; B swept, 1.5, 2 and 6, rounder obtuse corners and a blunt gore nose; C wide, 2.5, 3
  and 9, a long box.
- Picked (user, 2026-11-19): "from what i can see it's all good now with all three options so let's go for b". So B,
  swept: radius 1.5 on a 90° corner, 2 on a 45° gore and 6 on a 135° corner.
- Turns: a road vehicle picks its next track at the tile edge, so each turn is driven inside one tile. A junction tile's
  road bits give the stock T junction's tracks, and the track linking the far edges of the two roads meeting at the
  joint drives to the joint, turns and drives back out: 135° on a straight and a piece, 90° on two pieces. So a side
  street turns both ways, one way at 45° across the joint and the other at 135° beside it, slowed as a corner or more.
- A turn into a road that also carries through traffic keeps that road's path straight, so the turning vehicle takes
  its 45° at the joint.
- Refused in step 4: a junction on a diagonal dual carriageway (step 7), a third road on a junction tile, and a
  junction on a slope a piece refuses, a stop, a depot, a bridge head, a level crossing, a one-way road or tram.
- A junction's art spans its tile and the tile across the joint, so while it stands that tile keeps a shape the art
  draws: a flat plain straight of the joint's axis (or its half toward the joint, as a drag's end leaves it), pieces
  that carry on the junction's, or the junction tile that shares the joint, of the same kind. Its road type draws like
  the junction's: the same, or Road and Street, which look and power alike, so a player's Road crosses a town's Street
  diagonal and each tile keeps its own type. Motorway matches only itself. Refused there: any stop, a depot, a bridge
  head or tunnel mouth facing the joint, a level crossing in either build order, tram, a conversion to a type that
  draws unlike the other tile's, raising or lowering the land, a third road at the joint, and a pair beside a
  junction tile in either build order. A one-way road there is allowed. Two junction tiles never meet across an edge
  that is the joint of neither. Removing the road across the joint stays allowed, and the junction tile then draws as
  its own road bits give. Towns put no road works on either tile.
- Anyone joins a road to a junction or makes one on a town's or another company's road, as stock lets anyone add road
  bits. A straight laid across a diagonal takes the asked road type as stock does: it runs on the tile's type where
  that carries the asked one, converts where allowed and a diagonal takes the new type, and is refused otherwise.
- A vehicle turning back at a joint starts its turn where its lane ends there, on the straight, a piece running on or
  either piece of a V tile, so it never jumps.

## Dead pieces (user, 2026-12-01)

- A dead piece is a piece on a junction tile whose end away from the joint meets no road. It serves nothing. No stop
  or depot sits on a piece, and the tile already has its road. User: "is the nub necessary at all fr any game
  purposes? can't think of any. i'd remove it if you have no use for it".
- The game takes a dead piece up whenever a build or removal leaves one, so the straight bends into the diagonal in
  one curve. A piece left dead by that goes too.
- A one-tile click that would only add a dead piece is refused with that reason, so a side road off a junction
  starts with a drag of two tiles or more. A drag pays for no piece it leaves dead.
- Taking a piece up later costs and refunds nothing. Its build price stays paid, as for any road taken away.
- A piece under a vehicle or road works waits for the tile to clear. A motorway keeps its pieces, laid by its own
  rules. A town lays a stub ahead of its street and loses the stub only when the street is refused.
- Code and tests: [roads-diagonal-dead-pieces.md](../roads-diagonal-dead-pieces.md).

## Drags that build less than they mark (user, 2026-12-01)

- A second lane dragged beside a run stops where the pair would need two heights on one tile (one raised corner
  under the new piece, the first lane on the level half), since a road tile draws one ground under its pieces
  (docs/roads-diagonal.md Slopes). That stop is meant.
- The ghost shows what builds and the white tile borders mark the whole drag. The first refused tile's border turns
  red and the drag tooltip names the reason (user: "yeah red border with reason is fine"). Detail in
  [ui/road-drag-ghost.md](../ui/road-drag-ghost.md).
