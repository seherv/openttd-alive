# Diagonal motorway look

What a diagonal motorway piece draws and how that is checked. How the pieces are cut into tile sprites, who draws a
shared rail and the cut check are in [roads-diagonal-motorway.md](roads-diagonal-motorway.md) Look, the straight's
art in [sets-motorway.md](sets-motorway.md). Code cites the rows below by id (X2, F8, K9, U5). Read before changing
`motorway_section.py`, the painter's offsets, joints, dashes, caps or rails, or `motorway_look.py`.

## Section

`tools/roadset/motorway_section.py` (`ms`) holds the cross-section as data. Offsets are in tile units (16 to a tile)
across a carriageway's centre line. The straight's art is the reference, and the painter (`motorway_pieces.py`,
`mp`) and the look check read the same numbers.

- X1 Lane asphalt: sampled from the straight's lanes, same slots and shares.
- X2 Edge line: 5.0 to 5.5, slot 12, 1 px thick along a scan at 1x and 2 at 2x on every track
  (`LINE_THICKNESS`).
- X3 Edge line under a front median rail: painted on both sides, the rail hides what it covers. The straight paints
  it too (U2 B), and at 1x lifts each pixel the beam covers one row up, so the line runs unbroken above the beam.
- X4, X5 Shoulder asphalt: stops `inset(front)` inside the rail foot, 0.25 on a back side to 1.0 on a front one, so
  a front beam stands over the tile's ground. `front` is the side's frontness (F1), continuous, so nothing jumps
  where a bend turns.
- X6 Shoulder rail: foot at 7.5.
- X7 Median asphalt: on a piece up to its rail foot (U7 A), on the straight `max(5.5, rail - inset(front))`.
- X8 Median rail: 4√2 (5.657) on a piece, lone or paired, halfway to a partner's centre line, so a pair's two median
  rails lie on one midline. The straight's stands at 6.25, since two straights lie 16 apart and two pieces 11.31.
- X8a Midline at 1x: on a pair run the shared median rail's middle falls on a pixel edge, so its cell takes the right
  column and the left edge line keeps a dark pixel before it (line, gap, rail, line), the right one none. Kept (user,
  2026-11-29).
- X9 Rail: a beam from 1.0 to 1.8 up, posts 0.35 wide. Posts stand every 2.0 on the straight and 6 to a piece
  (8√2/6) on a grid fixed to the tile's diagonal (F7), each on whole pixel columns as the straight's
  `column_posts` puts them, so no post splits into two faint halves.
- X9a Post rows on the straight: on a rail that runs down to the right `column_posts` shows each post one row
  shorter than on the other facing, and the dead end's end rail (K14) has it on two of its four facings. Kept, not
  queued (user, 2026-12-01), since a fix changes every straight's rails.
- X10 Rail colours: a back rail's beam in slot 20, its top row 21, posts 19. A front rail's 21, 22 and 20.
- X11 Upright rail: where a line runs near upright on screen (F2) its rail is seen end-on, a cell one zoom wide in
  each pixel row in the back's beam slot, posts as ticks in the back's post slot. An upright rail is never front
  (U4 A).
- X12 Zooms: pieces paint 1x and 2x, and 4x is the 2x doubled as on the straight (U3 A).
- X13 Median ground: no shrubs on pieces (U6 A, user 2026-11-29). The straight keeps only Gemini's shrubs, recoloured to
  `GRASS_GREENS`, with the tile's own ground round them. A joint drops whole each art shrub with a pixel within
  `SHRUB_CLEAR` of its joint line, so the line never cuts one and the tile's ground shows where it stood.
- X14 Lane dashes: one code rule on straights and pieces (U1 B), 0.5 wide in slot 12. The straight's are 2.0 long
  on a 4.0 period, phase 1.5 from the tile edge. A piece's follow F8.
- X15 A dash gap, never a dash, lies on every joint line (F8a).
- X16 The joint: where a piece bends out of a straight, each side's rail moves from the straight's art to the
  piece's section inside the joint tile, never on the piece's own tile. Joints below.
- X17 Cap: across an open end, the rail on the cap line, asphalt `inset(front)` inside it, a turned edge line
  centred 2.25 inside it (`CAP_LINE_MIDDLE`). Every side line ends on the turned line. Caps below.
- X18 Cap place: a cap's rail lies on the tile diagonal its line runs parallel to, so two caps meeting at a tile
  corner share one rail line.

## Shared functions

Each value the painter and the check both need is one function, so neither computes it another way.

- F1 `ms.frontness(normals, side)`: how far a side faces the viewer, 0 back or upright, 1 front (a straight's SE
  and SW edges).
- F2 `ms.steepness` and `ms.upright`: a rail is upright where its beam's wall is narrower across a pixel row than
  the zoom, steepness under `UPRIGHT_AT` (0.75).
- F3 `ms.rail_front`: a rail shows its front's colours past `RAIL_FRONT_AT`, equal to `UPRIGHT_AT`, so form and
  colour switch at one place.
- F4 `ms.side` and `ms.asphalt_edge`: a side's section by kind, frontness and drawer (piece or straight).
- F5 `ms.Offsets`: per point of a piece's line, where each side's rail, asphalt edge and line stand, NaN where the
  piece draws none. `mp.edge_offsets` makes it, the painter draws from it and N1 reads it, so no second record
  exists.
- F7 `ms.post_places`: the post grid along a piece's diagonal heading in its tile's frame, so every cut and both
  pieces on a shared rail put posts alike.
- F8 `ms.dash_plan`: a stretch of lane line `L` px long on screen at 1x holds `round(L / 4√5)` dashes on a period of
  `L / count`, each covering its period's middle half, so dashes run as even on screen as the straight's (U5 A, user 2026-11-29). A
  stretch under half a period, as a stub's before its cap, holds none, since one dash there came out a 2 px tick.
- F8a Joint lines, which bound a dash stretch (`mp.dash_stretch`): a straight's joint line, `DASH_CAP_INSIDE` (2.5)
  in from a cap line (the turned line's inner edge), else the piece's tile edge or the line's end inside it. A lone
  piece (K12) holds no dash, since its lines close a box one piece long.
- F9 `mp.caps_of`: a line's caps, each moved along its heading onto the tile diagonal (X18). A lone piece's two
  caps stay on the tile edges it ends on, since one diagonal cannot hold both. The one way motorway code reads a cap.
- F10 `ms.cap`: a cap's offsets in from its line, by the frontness of its outward normal.
- F11 `ms.upright_column`: the left column of an upright rail's cell in a pixel row.

## Joints

- A piece's end that bends out of a straight has a joint (`joint_of`) on the straight's tile, whose place the engine
  reads per row from `_motorway_piece_joint`. Its joint line lies at the middle of a dash gap before the bend
  (`GAP_MIDDLE`). Up to it the cut copies the straight's art, past it the piece paints its own section, and its rails
  reach `JOINT_OVERLAP` (0.75) back over the art so the two leave no gap (`rail_keeps`).
- The straight's edges are per side a shoulder or a median by the joint's bands (`joint_edges`). A rail starts where
  a beam at that zoom lands on the art's rail pixels (`fitted_rail`), not at the art's measured offset, so it leaves
  the straight with no step.
- From there each side's rail moves along the diagonal until its straight part lies on the piece's (`moved_rail`),
  the asphalt edge with it, by the share of the way the rail has moved (`edge_offsets`). A ramp along the arc turned
  the rail past the straight's heading and back. N1 allows an asphalt or line edge to change as fast as its rail
  moves there.

## Dashes

- `mp.dash_mask` draws each dash F8 plans between the stretch's joint lines as a band one screen pixel wide along
  the line, its ends on whole pixels, so a level dash covers one row and never two half ones. A dash belongs to the
  piece whose arc holds its centre and is drawn whole across tile joins.

## Caps

- `caps_of` moves a cap onto its tile diagonal (X18). `cap_end` gives F10's offsets, and `finished_rails` cuts each
  side's rail back to the cap line.
- The end rail runs as one rail across the end from the outer rail's foot to the median rail's (`end_rail`). Where
  its line stands upright on screen it is drawn as end-on cells, else as a wall in the colours its outward normal
  shows (`cap_form`).
- Each lane's side lines end on the turned line, which reaches across to their outer edges, so a cap facing the
  viewer shows one joined line as a back cap does.
- A lone piece (K12) is a strip of its own per track (`lone_line`, `LONE_ENDS`), past the road's strips, with a cap
  at each end. Each end rail draws in its own cap's form (`on_cap`), so the pad shows a back end and a front end.
  Two lone pieces on one tile pair (`pairing`, K13): they share the midline rail and their caps lie on one line. A
  lone piece pairs with nothing else, so beside a run or a lone piece on the facing tile it draws alone.
- P2 Cap rail rows: a cap's rail that lies level on screen and under a pixel tall, as at 1x, takes the one pixel row
  the straight's `column_beam` gives it, and its posts start on the row below (`whole_rows`). Filled by cover it
  took 2 rows where it straddled a row border. A front cap reads line, one asphalt row, rail, and a back cap's rail
  lies on the same row, so a front and a back cap on one line (K11) meet with no step. A back cap's rail drew 2
  rows before that. The one row is kept, not queued (user, 2026-12-01).

## Look check

`tools/roadset/motorway_look.py` paints groups of pieces on the painter's own layers (ground slots and rail slots
apart) at 1x and 2x and measures them against the section, with the straight's tiles as the control. An element is
known by its slot and layer, never by colour. Run it from `tools/roadset` with `PYTHONPATH=.` as `motorway_look.py
[--rows K1,K4] [--workers N] [--short] [--plant]`. A full run paints for about 70 s at 8 workers. Listing the groups
takes about 7 minutes more after a change to the modules the painter imports (`mp.code_files`, gemini_cut's greens
included), else a second from its cache, which the painted cells share. `--plant` paints the control with one planted
fault at a time and fails unless each fault's measure flags it.

- K rows, the cases the group list covers: K1 a lone run piece, K2 a pair run, K3 a pair beside each partner shape,
  K4 a bend, K5 a joint, K6 a pair bend, K7 a pair where one side bends away, K8 a cap run, K9 a stub, K10
  staggered caps, K11 caps meeting at a corner. K12 and K13 (a lone piece with no road at either end, alone or two
  on one tile) are painted and judged in game. K14 and K15 (the straight's dead end, alone and beside a piece) are
  the straight's own cut ([sets-motorway.md](sets-motorway.md)), judged in game. K16 (sloped neighbours) has no
  groups yet.
- L1 Jog: traces each rail top, edge line and asphalt edge per scanline and flags a step or hop over 0.8 px at 1x,
  0.9 at 2x.
- L2 Section: reads each edge's offset across every unit along a line against the X rows, half a pixel allowed.
- L3 Blob: per band, slot set and shares against the straight's band, greens outside `GRASS_GREENS`, pixels past a
  rail.
- L4 Dash: each dash's length, width, period and slot against F8, a lane with no dash where F8 plans some, a stray
  dash where it plans none.
- L5 Rail build: slots by facing, rows per column, end-on width, posts at F7's places.
- N1 Numbers: reads each piece's F5 record, flags an edge changing along its line faster than the joint's rail
  allows, and two lines' ends that meet apart.
- The run lists about 3300 flags, mostly a bend's raster staircase and L1's trace of an edge line, which jumps where
  the line turns at a cap. It is a tripwire, so compare its counts per K row and measure before and after a painter
  change and look at what rose. The look itself is judged in game: `diagonal_show/motorway.sh` lays the scene and
  `bend_shots.sh` with `SHOT_SAVE=motorway` shoots it at 1x and 2x.
