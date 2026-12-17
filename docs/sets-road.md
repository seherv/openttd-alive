# Road set: roadset road art, lay-bys, yards and lights

Shared build rules are in [sets.md](sets.md). Motorway tiles, peels and their shows are in
[sets-motorway.md](sets-motorway.md).

## roadset/
- Road art, grfid `OAI\03` (DESIGN.md Roads and town streets). No NewGRF can change the paved ground every town road
  uses, so the engine draws lay-bys and crosswalks.
- `roadtypes.pnml` holds the speed ladder (DESIGN.md Highways), all drawn with the base road's sprites: `STRT` Street
  50 km/h, town-built and hidden from players, the base `ROAD` as Road 80 km/h, and `MWAY` Motorway 130 km/h, no level
  crossings or houses, never town-built. The engine finds each by label: towns lay streets in Street and main roads in
  Road (`GetTownStreetRoadType`, `GetTownMainRoadType`), and it hides Motorway from AIs and towns.
- ROAD introduces Street and Motorway, and the three types power each other, so every road vehicle runs on all three
  and road added to a tile of another type keeps that tile's type, where it would otherwise convert or fail.
- A save without the road set keeps ROAD unlimited and towns build it everywhere.
- It replaces OpenGFX's paved and grass T and X junction ground (sprites 1315 to 1319 and 1334 to 1338, `GROUNDS` in
  `junction_sprites.py`) and ships the `plain` look: OpenGFX's sprites at normal zoom with every lane dash reaching the
  junction middle wiped. The crosswalk cut wipes the same dashes, so crosswalks match the plain sprites pixel for pixel
  (`junction_crosswalks` checks). Each ground has its own crosswalks and zebra stripes in `road_lights.grf`, since its
  asphalt grain and verge differ.
- `piece_crosswalks.py` draws the crosswalks round junctions on a diagonal. A straight's is the stock zebra moved
  in. A piece's is drawn on the pixel grid in code, lying level or upright on screen: the stock's six bars in whole
  pixels, as wide and as far apart across the road and 3 units deep, in its light grey with white grain, never the
  stock sprite turned. A straight's wipes every centre dash it touches in the asphalt greys, so a dash beside it is
  whole or gone (`crosswalk_dash_scan.py` composes each over the straight and fails on a cut dash). Its gaps paint
  over the centre dash in the ground's asphalt greys, and so does one 1x pixel either side of the bars, so the run's
  dashes keep the stock zebra's gap, widened over any run dash it cuts so the dash goes whole. The own sprite and the spill split the
  pixels by OpenGFX's 1x tile scaled up, as the game's grounds cover them, so no bar pixel falls under the tile drawn
  next. 4x is 2x doubled. `bent_straight_crosswalks()` draws the straight's moved past a bend (`BENT_ARMS`, 5.625
  units from the mixed tile) over each bent ground, wiping its dashes too, at slot 2743 before the spills
  (`SPR_ROAD_BENT_STRAIGHT_CROSSWALKS`, 8 sprites); a zebra there draws the same. The scan fails one on a cut dash,
  white left between its bars or paint off the road.
- `tools/roadset/`: `junction_mockup.py <look> <count>` and `bay_mockup.py <look> <axis> <count>` ask Gemini for
  redraws, as `gemini_draw.py` does. `junction_sprites.py <look>` and `bay_sprites.py` cut the picks. `light_sprites.py`
  ships crosswalks, lay-bys and light posts in `road_lights.grf`, `bus_red_floor` for bus stops and `truck_hatched` for
  truck stops (`BAYS`), the diagonal pieces' sprites drawn in code (their slots in
  [roads-diagonal-junctions.md](roads-diagonal-junctions.md), last the open ends), and `--bus-bays <look>` or
  `--truck-bays <look>` with `--grf <path>` writes another look into a scratch build only. Rerun a cut after a new pick,
  never edit its sheets or pnml.
- `light_sprites.py` draws its sprite families and each strip's spills in a process pool under nice, sized to free
  cores and free memory (`WORKER_MB` 400, a worker peaks near 280 MB) and at most 16, and gathers them in order, so
  the grf is byte for byte the serial one's. The same sprites took 10 minutes on 6 workers, down from 26 serial. With
  the open ends drawn by their other end, a build takes 16 minutes on 8 workers on a loaded PC, the spills of the open
  strips its longest part.
- The diagonal road tools (`half_piece_sprites.py` and every script that imports it, `light_sprites.py` included)
  need `uv run --with scipy` beside numpy and pillow: `nearest_indices` queries a KD tree. `light_sprites.py` stops
  before writing the grf when a strip scene fails the joint check
  ([roads-diagonal-casts.md](roads-diagonal-casts.md) Joint check).
- All road paint cuts 4x on the 2x grid and doubles it (`PAINT_ZOOM` in `junction_sprites.py`, user 2026-10-20).
- A lay-by is cut 3 units deep (`DEPTH` in `bay_sprites.py`) from Gemini pictures drawn 2 deep (`PICTURE_DEPTH`, which
  `bay_mockup.py` sketches and `canonical()` compares against). Its kerb and floor are OpenGFX's own pixels, its kerb
  rows moved out to the cut and its gutter laid in the hole, so Gemini gives only the line and the furniture. Each axis
  cuts its own furniture, never a mirror (user: a flip puts light and shadow on the wrong side). New references sit on
  muted slate (`BACKDROP`): pure blue tinted the glass cyan and white turned it white. The line is drawn from the
  sketch a whole unit apart in the median of Gemini's colour, each mark's middle pixel kept, and each piece shows only
  its own tile's pixels (`own_tile`), so no mark doubles at a tile edge. A dash stops short of the edge (`LINE_MARKS`),
  since one ending on it put a pixel on the next tile's sprite.
- Both cuts draw their furniture through `regular_furniture.py` (user, 2026-12-02: a two-tone roof, shapeless
  bollards and shed backs). Each sketched box keeps its sketched outline, and each face takes one colour, the median of
  that face over every picture of the look or kind, grained in gentle steps. A picture face (glass, poster, flowers,
  crates, a sign's bus) keeps Gemini's shading round that colour, a marks face (a lay-by shed's front) only its door
  and window. Where the palette puts two faces the sketch shades apart on one slot, the darker steps down. Every face
  but a picture's takes edge rows in its colour one ramp step off, over the grain, so every copy shows the same row
  (user, 2026-12-02): a wall's top pixel in each column lighter and its bottom pixel darker, a roof's front rim
  lighter. They are found on the whole box alone, so a box in front or a yard's tile split adds none (`edge_rows`),
  and a marks face keeps its marks on them. A cut stops before writing when a piece fails a check: paint
  off the sketch's outline, two such faces in one colour, a flat face off its colour or its edge rows off one step,
  copies of one face apart between pieces, or a dot missing, stray, out of step or run into the next.
- Yards: `yard_mockup.py draw <kind> <facing> <deep|single> <count>` sketches a yard and sends it to Gemini, and `pick
  ... <n>` keeps a picture beside the reference it was drawn from
  (`art/deep_bays/yards/<kind>/<facing>/<picture>/`). `yard_sprites.py` cuts the picks
  into `art/deep_bays/yard_sprites*.png` and `yard_sprites.json` (each piece's box and offsets per zoom) and draws the
  previews. Every head piece comes from the deep picture, since Gemini left 1-deep bus yards open at the front.
  `light_sprites.py` ships them in road_lights.grf, 34 pieces per kind and facing, and a piece the cut lacks gets a
  1x1 clear sprite, so the slots stay fixed for `YardPiece` in jgrpp's `road_yard.cpp`.
  - Each tile's inbound lane has a floor of its own (`floor_piece`). A bus yard's is brick red asphalt under the
    sketch's dots, a whole unit apart and each in the middle of its unit so none crosses into the next tile, in the
    median colour of Gemini's (`dot_colour`), since Gemini's own dots wander.
    A truck yard's is the truck lay-by's yellow hatched box, its stripes counted in tile units so tiles join. The
    engine draws it on the ground before every box (`SPR_YARD_FLOORS`, 32 sprites before the casts), since a
    platform's box sorts over the vehicles in the lane on the NW and SW facings. There the right platform's face also
    hides the dotted line, as on the lay-by.
  - The furniture is drawn regular as the lay-by's is, each face's colour pooled over every facing and picture of the
    kind. A box a tile split cuts keeps its whole outline: each pixel goes to the tile whose part covers most of it,
    and the other tile's part still hides what stands behind it there. The cut fails on a pixel of a whole picture's
    furniture that no piece draws (`split_problems`). A shed's back wall is flat yellow, though Gemini drew doors on
    some. The fence is its sketched posts and a checkerboard mesh over its sketched box in the posts' grey
    (`mesh_colour`), since Gemini drew the mesh thick on some facings and barely at all on others. A lighter mesh
    vanished over the concrete behind a near fence.
  - `ground_piece` draws each sketched shade of platform and kerb at one grey in every yard (`face_targets`):
    `GROUND_SHADE` (0.8) of its median over all pictures, since one picture's concrete came out lighter.
- Light posts: `light_posts.py draw <direction> <count>` asks Gemini for a post with every lamp off, as `gemini_draw.py`
  does. `light_posts.py cut` cuts each `art/traffic_lights/<direction>/gemini_picked.png`, finds each lens and lights
  the 4 lamp states by palette. Its cut gives the toolbar icon and cursor. The posts the engine draws are
  `light_views.py`'s: `draw <sheet> <count>` sketches the shipped post turned to face each arm's traffic, 4 posts a
  sheet (`right` and `left` for each driving side, `walk` for the pedestrian head alone on an arm no vehicle comes in
  by), and sends the sketch to Gemini with the front view's pick. `cut` cuts each `<sheet>_picked.png` the same way,
  into `views*.png` and `views.json`. The `diagonal_right`, `diagonal_left` and `diagonal_walk` sheets face the
  diagonals for posts on piece arms (up the screen, then round clockwise; the side two turned 30 degrees toward the
  camera so their lenses read) and cut into `diagonal_views*`, shipped in road_lights.grf at slot 2691, 40 sprites
  (`SPR_ROAD_LIGHT_DIAGONAL_POSTS`).
- One-way arrows: `arrow_shape.py` holds the arrow every code-drawn one-way arrow takes (diagonal pieces, motorways,
  straights) and its paint, as OpenGFX's own arrows: white (15), with grey (9) on pixels the shape covers only in
  part, and no grain or wear, which ate the borders and heads (user, 2026-11-20). The 4x is the 2x doubled.
  `straight_arrows.py` draws a straight one-way road's arrows in each lane, heads in a centre dash gap, level and on
  both slope kinds, shipped at slot 2731 before the spills (`SPR_ROAD_STRAIGHT_ARROWS`, 12 sprites). jgrpp's
  `GetOneWaySprite` picks them for roads, bridge heads and drive-through stops. A road type's own one-way sprites and
  the no-entry sign of a road closed both ways stay as they were.
- `bay_show/run.sh <dir> [months]` builds the `BayShow` scene of every stop shape with our industry, vehicle and road
  sets, with a country road where a semi stands in a 1-tile truck lay-by, a semi and a box truck in a 2-tile one and a
  bus in a bus lay-by while buses and trucks pass, and `bay_show/shots.py <scene dir> <binary> <out dir> [steps]...`
  shoots it paused on `:84` at each zoom, logging `peeps_bays`.
  `bay_show/contact.py` lays the looks' shots out as contact sheets (`art/road_stops/contact_*.png`), and
  `stop_colour_mockup.py` repaints its bus and truck scenes in colour through Gemini (`art/road_stops/colour/`).
- `deep_bay_show/run.sh <dir> [months]` builds yards (docs/peeps-roads.md Yards) with an AI: a scene of truck yards 1
  to 4 deep and bus yards filled with semis, box trucks and buses, a row that measures each vehicle's hold per depth,
  yards beside town streets, and a row of named tries the yard rules must allow or refuse. It fails on a try with the
  wrong outcome, a road into a head or a stuck vehicle. AI errors for our strings read `ERR_UNKNOWN`, so read a refusal's
  text with `peeps_motorway try` on the end save. `deep_bay_show/shots.py <scene dir> <binary> <out dir>` shoots the
  scene on `:86` at normal and 2x zoom, and `deep_bay_mockup.py <look>...` sends the 2x shot to Gemini for each deep
  bay look in `art/deep_bays/`.
- `light_show/shots.py <scene dir> <binary> <out dir> [poses.json]` shoots a `tools/roadlights/` end save's lit X, T,
  hillside T and oneway X at each zoom, in the same poses for every build. `light_show/contact.py <out dir>
  <name>=<shots dir>...` writes the sheets.
