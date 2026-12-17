# Highways: interchanges

Raised (user, 2026-10-29): "our motorway exchanges are a bit... dumb. any suggestions to improve this?", with a shot
of two junctions built in play.

## What the shot shows

- A road meeting a motorway: one two-way ramp on the near carriageway, and the road bridging both carriageways and
  turning back in a hairpin to reach the far carriageway's kerb. Crosswalks paint the junction between them in open
  country.
- A dual road crossing a motorway: the motorway ends on both sides into an at-grade crossroads of ordinary road, so
  all its traffic meets four junctions.
- OpenTTD can't stack a bridge over a bridge, so only 2-level shapes fit: diamond, trumpet, cloverleaf and partial
  cloverleaf.

## Decided

- Hand-built, no template tool (user, 2026-10-29: "building exchanges is part of the fun of the game, but i'd also
  like it to end up being functionally similar to a diamond or whatever exchange"). Smarter drags and pieces, so a hand
  build can work like a real interchange.
  Reopened 2026-12-16: a Ramp button builds one slip a drag or a crossing's corners ([ramp-tool.md](../ui/ramp-tool.md)).
  A whole interchange in one click stays out.
- No crosswalks on motorway arms (user, 2026-10-29). Read as: a junction arm whose road leads to a ramp or a
  motorway tile draws none, and the junction's other arms keep theirs, so walkers still cross the crossing road.
  Built (jgrpp d6e037d261): the arm's road is followed up to 16 tiles. How a far ramp's build reaches the junction's
  walk zone: docs/walk-zones-lights.md.
- The stripes at some ramp mouths are not crosswalks. The Y-axis ramp pieces `edge_y_ne_ramp` and `edge_y_sw_ramp`
  in `art/motorway/cut_0` carried zebra stripes from the Gemini cut, so every ramp on a motorway along Y showed them.
  Recut without stripes (jgrpp 1e1f27adf0).

## Diamond test (2026-10-29, `tools/roadset/diamond_show`)

- Both diamonds build from today's pieces and run clean: 3915 moves, none wrong-way or stuck, all 8 slips used.
- Ramp path (diamond 1): road dragged to the kerb makes a ramp, then the slip is made one-way. One-way takes only
  straight tiles and refuses a drag that includes the ramp, so 4 slips need 8 one-way drags, each started a tile off.
- Split path (diamond 2): 2 tiles of motorway off a split or into a merge, then two-way road. No one-way needed.
- Either way the crossing road is bridged as a separate step, since a road drag across a motorway is refused whole.
- Speeds on the original model, 130 km/h coach: an exiting coach drops to 102 on the join tile and 104 on the first
  slip tile, ramp or split alike. A coach right behind it held 130 at every sample, so the cars behind don't brake.
- Every slip meets square on, and the slip junctions on the crossing road draw crosswalks.

## Decided 2026-10-29, building

- A join counts as a lane change only where it draws as a peel (user picked "Only on peels" after the diamond test).
  No braking for the turn there, so a leaving car slows on its slip road and a joining car keeps its slip road speed.
  A square T keeps the corner brake, so a slip built to peel flows better. Built with the peel look.
- A peel look (user picked): a slip road that turns to run alongside right after the join draws as a lane leaving,
  now the 3-tile painted peel under Picked. A slip road that goes straight away still meets square on.
- A road drag across a motorway builds the bridge (user picked), refused whole only where a bridge can't stand.
  Built (jgrpp 8662f96f25):
  - The type is the road bridge type last picked if it spans the drag, else the plain one ([bridges.md](bridges.md)).
  - One plain tile between two motorway runs goes under the same bridge.
  - A standing road bridge on the line is kept, and the drag only sets its one-way.
  - Script drags keep the refusal, since AIs don't need it.
- Built with it: a one-way drag skips ramp and motorway tiles, and refuses only a drag of nothing else.
- The rule is `peel_end` in `motorway_tiles.py`. The first cut's one-tile peel pieces (d213407) are deleted, and the
  Y ramps' recut without stripes stays.
- That cut fails a check (2026-10-29): the peel's kerb lines wobble, guardrail bits float, the dark slip ends in a
  point where the grey road starts, and the motorway slips are thin strips. Every slip also jogs out a row before
  its crossroads, since a bridge head on flat ground takes no junction (JGRPP adds road bits only to a head on a
  slope, `HasBridgeFlatRamp`).
- Fix (user, 2026-10-29): spread the peel over a few tiles, "gradual like the other art for merges you already
  built well", and show checked examples before implementing anything. Cars have crossed into the slip row by the end
  of its first tile (roadveh_movement.h), so the lane can't drift slowly. The gradual part is the gore: a taper on the
  slip's first tile, then a gore, either painted and hatched or a grass V, over the next two, then the road slip fades
  to grey. The slips get longer straights either side of the step out to the crossroads. The Gemini key is at its
  credit floor, so the pieces are coloured by the cut from the code sketch.
- Examples checked (2026-10-29): a taper boxed into the first tile, round the stock cars' right-angle turn, works
  with today's car paths but reads as a square apron. A smooth taper over one tile reads as a hard edge on screen, and
  stock cars cross its rail. A taper over the first three tiles reads gradual, and needs cars drawn drifting across
  those tiles, drawing only, since stock cars turn within the first tile. All share the motorway slip's S-bend defects
  into the crossroads (rail stubs, a dark wedge where it turns to road).
- Picked (user, 2026-10-29): the 3-tile taper with the painted gore ("painted looks really really nice"). A road slip
  after the taper must be one-way ("it MUST be one way for obvious reasons"), set by the drags:
  - A peel needs its slip to turn alongside on its first tile and run straight alongside 3 more, and a road slip to
    be one-way with the carriageway's flow. Else it meets square on, with the corner brake. A slip made two-way again
    by hand draws square on.
  - A player's road build that leaves a road slip peeling off a ramp sets its straight tiles one-way with the flow,
    from the ramp to the first junction, at most 16 tiles. With no junction in reach, only the peel's own tiles.
    One-way takes only straight tiles, so bends stay two-way, and a wrong-way car still can't pass the straights.
  - Cars on a peel are drawn drifting across the taper's three tiles, drawing only. Their logic keeps the stock turn,
    without the corner brake.
  - The road slip's fade tile drops its centre line, since the slip is one-way.
- Build steps: the art fold (the 3-tile painted peel as the only peel, the S-bend defects fixed), then the engine
  (port the peel rule, ship and draw the pieces in `motorway.grf` with the Y ramp recut, the one-way drag, no corner
  brake on peels), then the drift drawing.
- Engine draw built (jgrpp 97232bc80c, 69f775b523): all 16 joins in `peel_show` peel, no control does. Defaults I
  picked (2026-10-29), the user can overrule: the road slip's pieces fade into the road set's road look, since the
  joint to the next road tile stepped from motorway asphalt to lighter grey, and a bend leading straight into its own
  split or merge is exempt from the ramp clearance, so the split-first order builds like the bend-first one.
- Built (jgrpp d979a63fd2 to 31e617ee62): the one-way drag, all or none, no corner brake on peels, the drift
  drawing, and peel reach redrawn on road changes. Only a player's road drag sets the one-way (my default): a peel
  finished by the motorway tool, terraforming or a road type change stays two-way and square until a redrag.
- Known looks (2026-10-29): a motorway slip ending in a road steps from wide motorway to narrow road at once. A drawn
  drifting car keeps its stock sprite facing. Neither is caught in a shot of a car mid-taper yet.
- The S-bend defects came from cut_0's X shoulders before a road at the low end, which Gemini's first `straight_x`
  try drew as a slip curving off. Any motorway ending in a road that way showed them, so the cut takes them from the
  second try.
- Merged into `peeps` 2026-10-30 (jgrpp 8662f96f25 to dead12134c), the last commit rounding two slip bends' inside
  corners from rounder Gemini tries. Open: road changes other than a road build (level crossings, drive-through stops,
  waypoints) don't redraw peel reach, and the two looks above.
