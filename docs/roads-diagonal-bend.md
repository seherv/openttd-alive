# Diagonal road bends and ends

Code reference for the ends of diagonal road pieces, split from [roads-diagonal-drawing.md](roads-diagonal-drawing.md):
the bend across the joint, square tapers, open ends and pair caps, and the sprite slots 447 to 478 and 859 to 938.
Read before changing `tools/roadset/bend_sprites.py` or a piece's end.

`tools/roadset/bend_sprites.py` draws it, `half_piece_curve.py` drives it.

- An end that runs on into the opposite parallel piece is diagonal. A piece with neither end running on is a lone
  piece. On a piece with one end running on, the other end spreads its bend across the joint when the tile across can
  take half, else ends square. Tiles that take half:
  - A flat plain straight road of a type drawn alike (`RoadTypesDrawAlike`), at the piece's height, one-way or zebra
    allowed: a 45 degree split. The piece tile owns the bend scene, and its cut on the straight, where it differs from the straight painted
    alone, is a bend layer cast drawn over the stock sprite (`road_bends.py`, [roads-diagonal-casts.md](roads-diagonal-casts.md)). The straight drives the bent half. A zebra's stripes
    lie where its crosswalk would ([road-lights-room.md](road-lights-room.md) Zebra past the bend).
  - A right-angle piece whose own other end runs on (a V): a 90 degree split, both pieces bent.
  - Everything else takes the square end: junctions, slopes, bridge heads, tunnels, stops, depots, level
    crossings, tram, road works, dead ends, road types drawn unlike it (Motorway) and stock corners. The paved
    straight before a lay-by stop takes the bend: its bent half ends 8 units in and the stop's taper starts 10 in.
    An open end, where nothing meets the edge, stops short of it (below). A square end draws the run-on piece heading straight to the edge
    midpoint, tapered to the stock arm there: the user took that over an S kinked toward the square heading. Its lane
    runs the diagonal to the edge and eases across over its last 4 points, fewer on a short lane eased at both ends
    (`ease_end`), to within a unit of the stock lane there, so it steps onto the next tile's stock table by a unit. The
    generator refuses a lane that steps back.
- The bend is one fillet reaching `BEND_REACH` 5.6 either side of the joint (radius 13.5 into a straight, 5.6 in a
  V), full width. 5.6 is the V's limit: its fillet centres on the shared tile vertex, and a wider one bends the V's
  lanes and puts the inner kerb past the piece's half. A bent half reaches past the fillet to the dash gap
  at the tile's middle (`half_depth`), and its cast leaves the stock pixels off the bend.
- Dashes on a piece sit every 8 pixels across the screen at 1x on a pixel centre (`DASH_SCREEN_PERIOD`), as a stock
  straight's step 8 across. A spread end meets the stock straight's own phase: the gaps ease between the two spacings
  as a linear ramp plus a sine bump sized so the run gains a whole number of periods (`eased_road_x`, `fitted_rise`).
  The easing starts at the last dash on the diagonal's grid before the fillet's tangent point (`last_grid_dash`), and
  each dash draws its nominal length whatever the easing's local spacing (`nominal_dashes`), so no dot by the bend.
  The easing ends on the stock straight's first dash past the bent half, so the half's last dash shares the misfit.
  A square end keeps the run-on dashes, except that a dash nearer than 6.5 px to the stock straight's first dash
  across the edge moves a 1x pixel in (`square_end_dashes`).
- A square end narrows the run-on band to the stock arm's through a signed across u = (1 - s) a + s d (`taper_across`,
  `TaperFrame`): a is the arm's across, d the run-on diagonal's. s is a smoothstep of the depth in from the square
  edge, reaching 1 at 1.64 units, where the band's kerb nearer the shared corner crosses the run-on edge. The paved
  kerb's outer line crosses that edge 0.22 from the corner, so s also eases to 1 over the same depth in from the
  run-on edge: s = 1 - (1 - s_square)(1 - s_run). u is the arm's across on the square edge's band and the diagonal's
  on the whole run-on edge, so rows, kerbs and kerb shade match both neighbours. The band is |u|. The dashes keep the
  run-on centreline's across, since u's zero line is an S off it by up to 0.48 units and a dash on it breaks.
  The centreline and the other end stay the run-on piece's.
- Where a taper scene draws (below), the band on the shared corner's side is never wider than the run-on diagonal's
  (`Centreline.joined`), so that kerb runs straight to the square edge 1.64 units from the corner, nearer than the
  stock arm's kerb at 3.5. The eased kerb's S there left a pavement V where it met the arm's kerb on the stock tile
  (user, 2026-11-26: "same 'sidewalk overlap' problem"). The strip keeps the eased kerb, so a square end beside a
  crossing, depot, stop, bridge, tunnel, tram or anything else no taper scene draws over meets it as before.
- The stock tile takes the join as a taper scene (`road_tapers.py`): its pavement lies outside the diagonal's kerb, the
  arm's and, at a T, crossroads or stock corner with an arm toward the shared corner, that arm's, opened by a disc so a
  fillet joins each pair: radius 6 against a straight (the 135 degree bend's), 1.5 at a corner arm, which leaves a
  small kerbed island. The cut is that scene inside the stock tile's quarter at the shared corner where its field
  differs from the stock road's down to 1.5 units into the asphalt, or on a straight where the stock draws another
  class than the painted twin, plus a cut on the piece tile itself where the joined band differs from the eased
  strip. The game picks the case from the stock tile's road bits and ground (`RoadTaperScene`): a straight going on,
  or a T, crossroads or corner with an arm toward the shared corner (flat only, as its cut has no sloped sprites).
  It draws none on a sloped piece tile, across a dead end or a corner turning away, on another ground, road look or
  setts, motorway, tram, road works or a motorway peel, so those keep the eased kerb. A one-tile stub
  whose far end is open takes the row for an open far end, whose own cut paints the piece with that end's open cap.
  The own cut draws unrecoloured, as the piece's strips do.
- On a sloped stock straight the taper cut is the scene's field difference alone. The pick of pixels the stock draws in
  another class than a flat painted twin would speckle OpenGFX's slope sprite, which no flat twin matches. The cut's
  colours take the slope's shade (`slope_shade`): OpenGFX draws its sloped straights a ramp step or two off the flat
  one, greys darker on slopes 12 and 6, so a flat-toned cut showed as a mottle at the slope's foot. Each palette ramp
  shifts by the median step from the flat straight to the sloped one at the same tile points, which keeps the grain.
  Ramps split where a run of 8 changes hue (`RAMP_BREAK`), the dash white 15 stays, and a ramp sampled under
  `RAMP_SAMPLES` 16 times keeps its colours.
- An open end, where no road or tram on the tile across meets the edge (`HalfPieceEndOpen`), stops square across the
  run `KERB_HALF_WIDTH` 5.5 units back from the edge midpoint, so the band's corners stay on its own tile, as a stock
  dead end turned to the run. The run gives up that length rather than kink (user: "i'd rather lose some
  upper sidewalk than have kinks"). Its asphalt stops a kerb's width behind the cap on every roadside, and a paved one
  draws a kerb across the end and a pavement apron 2.5 units past it, which spills onto the tile across as the strip
  does. The end kerb's outer corner meets the tile vertex beside the open edge, so its tip lies on the run-on tile,
  the one across the piece's other edge, and its corner on the tile across the open edge. Both tiles draw that part
  over their own pieces, caps, junction halves, crosswalks, lanes and road overlays (the kerb layer of
  [roads-diagonal-casts.md](roads-diagonal-casts.md)), whatever the tile type that takes spills: road, motorway
  and peel, level crossing (under its rails), clear, trees, houses (under their NewGRF sprites) and plain rail, where
  the corner skips a corner track as a spill does. A dash whose centre lies less than `DASH_CLEAR` 2.25 units in from the
  end kerb drops whole. On a slope it draws the same, its strip from `SPR_ROAD_SLOPED_STRIPS`. An
  end is open whatever its other end does: run on, spread into a straight or a V, or capped at a junction's joint. Each
  of those has its own open sprites and strips, the joint one's asphalt cut along the joint's diagonal. A lone piece
  still draws the stock corner. The `Open` end kind picks the open strip, and the lanes stop at its kerb by the
  same kind ([roads-diagonal-driving.md](roads-diagonal-driving.md)).
- A pair's open ends share one cap line through the tile's middle. Where both carriageways end there, or one ends and
  the other is open at neither edge (it runs on, or a road meets it as a fallback), the pair tile owns a cap scene
  (`PairCapIndex`, [roads-diagonal-casts.md](roads-diagonal-casts.md)): the end kerb runs on across the median, asphalt
  joins the carriageways for `NOSE_GAP` 3 units in from it, and the median stops in a round nose with its kerb.
  `pair_caps.py` paints the scene from one field of both roads, with no frame or blend strip, and its cut is where it
  differs from the two pieces drawn alone in track order (`cap_plain`).
- Where only one carriageway ends, it turns back as a U (user, 2026-11-26: a square hook read as no join), and the scene
  draws that carriageway whole: the game leaves out its piece, strip row and asphalt band (`PairCapOpenTrack`). The
  pair tile's own cut therefore draws that band on every pixel of its sprite, also where a pixel's centre lies past
  the run-on edge, which no neighbour's sprite covers (`own_tile` in `cap_plain`). The
  outer kerb runs straight to where it crosses into the pair tile, since the run-on tile draws its own band, then draws
  an S onto the partner's inner kerb (`u_turn`): a turn on a circle touching it there, then a reverse turn tangent to
  the partner's real kerb. The two radii add up to the way across to the partner's inner kerb along the normal, read off
  both real lines. Each takes half, except that the first is capped so its quarter toward the cap stays on the pair
  tile, and the reverse takes the rest, which can run on along the partner's band. A square partner's kerb turns away on
  the pair tile, so there the reverse turn runs on past it and lands tangent to the stock arm's straight kerb `S_LAND` 2
  past the partner's near edge (`s_landing`, `s_kerb`). At that edge the S lies within 0.1 unit of the stock kerb, so
  the tile past it draws its own stock straight and the scene leaves it clear. A running partner whose asphalt edge
  passes within `CORNER_REACH` 2 of the pair tile corner past the U's end, the one its traffic drives toward, on its
  inner side, ends the reverse turn level with that corner (`corner_landing`), as does the cap facing it across that
  corner. The grass tongue between the two U's then ends in one round tip, and the partner's kerb opens through the
  corner. A partner ending in a straight or V at the cap bends its kerb away from that corner, and there the S rounds
  into it. Past a V the partner's kerb runs parallel to the circle's exit, so no reverse turn reaches it there. Between
  the centrelines the asphalt runs from the circle's centre to a round nose `NOSE_GAP` in from the cap line, sized from
  the gap. The partner keeps its own field, so its rows stay its own. Rounding two fields into each other spikes where
  they meet at a sharp angle, as where a partner that bends away or ends meets the U, so the grass on the pair tile is
  opened on a 0.1 unit grid instead (`u_rounded`): each corner the kerbs make turns through a circle of `U_FILLET` 3,
  the median past its nose through one as wide as the median allows, so every partner kind turns through the same arc
  and round nose. That opening, the reverse turn and the S's asphalt apply on the partner's inner side only
  (`partner_inner`, one sign for the whole line read at the cap's foot, since a per-point side flips across a bend), so
  the partner's outer kerb, its bends, tapers and V corners stay its plain strip. On the pair tile a band keeps its
  straight rows where its kerb is drawn and no other drawn kerb lies within `BULB_EDGE_ROW`, the ending band only past
  the circle's centre. The rest takes lane rows laid round the turn (`u_lane_depth`; user, 2026-12-01: OpenGFX's
  crossroads middle read there as a pale smudge): `FLANK_DEPTH` 3 of dark flank by depth from the nearest drawn kerb,
  then a light centre along the partner's centreline, the ending lane's up to the turn, and an arc from it round the
  median's nose onto the partner's. The arc carries dashes a lane's period apart over its first `ARC_DASH_SHARE` 0.72,
  so none runs into the partner's own, and reads the stock columns of a dash under each, so the stock's light patch
  sits on every dash. The flat middle between flank and centre, and a centre with no dash (the arc's bare end, the
  ending lane past its last kept dash), draw as a junction's box does
  ([roads-diagonal-junctions.md](roads-diagonal-junctions.md) `flat_middle`, `BARE_SPAN`). Off the pair tile none of this is drawn.
  The ending carriageway keeps only the dashes reaching the run-on tile. Off the pair tile its pavement casts in the
  verge layer, under the receiving tile's roads, and its asphalt in the road layer.
- A one-sided cap's scene is keyed by the partner's whole drawing, its end at the cap then its far end, each running
  on, square, into a straight or into a V, with at most one spread and never a spread beside a square end, since
  `drawn_shapes` draws none (`PARTNER_DRAWINGS`, 8): 17 kinds per pair end, grass and paved. `half_piece_tables.py`
  writes `_road_pair_cap_partners` from the strips' own end mapping (`drawn_shapes`), so the cap and the partner's
  sprite cannot disagree. Snow and desert draw the grass scene. A pair always sits flat or on a levelled foundation,
  so the own-tile cut is flat only. A Z tile, its carriageways open at opposite edges, gets no cap.
- A kerb's shade fades with its facing over half a unit of `lit_kerb`'s facing either side of the turn (`lit_weight`,
  `KERB_FADE`): each pixel takes the kerb grey nearest the mix of its light and dark samples (`kerb_shade`), so a
  diagonal's light kerb dims into a straight's mid kerb across the bend instead of stopping. An ordered dither read as
  a checkerboard on a kerb two pixels wide.
- Slots 447 to 478, `track` counted from `TRACK_UPPER`:
  - Combos 0 and 1 of the shipped 16 become the spread into a straight at the second, then the first, end. Combo 2
    (both square) goes unused, since a lone piece draws the stock corner.
  - 447 to 454 grass V ends, 455 to 462 paved: `base + 2 * track + (V at the second edge)`.
  - 463 to 470 grass square tapers, 471 to 478 paved: `base + 2 * track + (square at the second edge)`. Snow uses
    grass. `bend_sprites.py` `square_ends(roadside)` draws them.
  - 859 to 898 grass open ends, 899 to 938 paved (`SPR_ROAD_HALF_PIECE_OPEN`): `base + 8 * other end + 2 * track +
    (open at the second edge)`, the other end running on, spreading into a straight, into a V, square at road a single
    piece cannot spread into, or capped at a joint (`OPEN_FARS`), strip index 32 to 71. `bend_sprites.py` `open_ends(roadside)` draws them from `strip_spills.py`
    `open_line`.
- Lanes: `drive_lane_ends(piece, ends, forward)` gives a spread end the both-diagonal lane's point count, and
  `straight_drive_lane(entry, bends)` a bent straight's 16 points. Both come from `bend_path`. The `__main__` checks
  hops of at most 2, every point on the tile, and each point within a unit of the lane.
- Asphalt and kerbs take their colours through `class_fill`: each pixel reads the nearest pixel of its class in
  OpenGFX's straight, so a resample never falls on another class and keeps the grain along the road. A kerb's shade reads
  only the stock kerb's half nearest the asphalt (`KERB_INNER`), where it is solid, and covers the kerb's inner
  `KERB_LINE` ([roads-diagonal-drawing.md](roads-diagonal-drawing.md)).
- Every lamp or tree of a single piece, V end or bent half stands on the kerb or the pavement strip (`bend_seams.py`
  `check_spots`, feet read from OpenGFX's sprites). A straight leaves out its trees in a bent half
  (`InStraightBentHalf`), since the stock spots stand on the bent road. Its lamps stand on the middle line, clear of it.
- `bend_sprites.py`'s `__main__` runs `bend_seams.py`: each join composited flat, at 1x and 2x, on grass and paved,
  painted again from labelled sources. It flags road off its band, ground holes, stray pixels, an edge step across a
  boundary, kerb shade flips, dash gaps off the period, a mean or spread step in the asphalt or a kerb across a
  boundary larger than OpenGFX's own between stretches of a straight (skipped where neither side is ours, as a lone
  pair's clipped stock corners), and a scene's asphalt or kerb tone off the stock pixels it reads. A dash's two gaps
  may differ by 1.25 px on a straight, 2 round a bend and 2.35 beside a stock dash, OpenGFX's own change from a
  straight into a corner.
  Square ends meet a T junction, a crossroads, a straight, a stock corner and nothing. A pixel near a boundary is
  carried to it along its road's across (the band's u on a taper), over the stretch round the road's centre where
  that across keeps rising or falling, so a curving kerb lands where it meets the edge. A taper scene is judged
  against its own field: the piece takes the joined band, and the stock tile's quarter a road whose across is the
  scene's field, spread evenly between the diagonal's kerb and the straight's far one (`taper_scene_field`).
