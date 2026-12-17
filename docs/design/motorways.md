# Highways: motorways

Wanted (user, 2026-10-22: "yes make motorways"): drawn unlike other roads, with ramps, at ground level behind rails
rather than raised. A motorway is a fast road type that towns never join or build beside, met only at ramps, and it
cuts walk zones. Code comments cite this page as `DESIGN.md Highways`.

## Shape and rules

- No extra lanes, since road vehicle movement assumes one lane each way per tile. Each carriageway is a one-way road, so
  it runs two lanes one way.
- Shape A (user, 2026-10-22): two one-way carriageways for right-hand traffic. Ramps are JGR's one-way side junctions
  drawn with a taper. Players build interchanges by hand, bridging the crossing road over. No stops, level crossings or
  trams.
- Speed ladder (user, 2026-10-22): town streets 50 km/h, main and country roads 80, motorways 130, since a motorway is
  only faster if other roads are slower.
- Motorway is its own road type in the Road menu (user, 2026-10-23). It opens the usual road toolbar with the stop,
  depot and one-way buttons greyed out, and a tooltip says why.
- Every motorway tile is one-way, the way it was dragged, and the player lays each side by hand, so the sides can part
  round an obstacle (user: "i don't like that dependency", "sometimes you want the highway to take different paths
  around an obstacle anyway"). Nothing ties the sides together, so demolish, bridges and tunnels act on one side. The
  drag's outline shows its tiles with their arrows from the first tile and round bends (user: "make sure the ghost that
  shows where the road will be shows up properly").
- A ramp is an ordinary road dragged up to a motorway edge with no motorway beside it. That tile becomes a one-way side
  junction used to leave and to join, the tiles either side get the taper, and motorway tiles that can take a ramp
  light up during the drag.
- No stops on a motorway (user, 2026-10-23), so buses stop on the roads off its ramps.
- Waypoints and merges (user, 2026-10-23, so routes can be forced through motorway systems that intermix). A waypoint
  stands on a straight flat motorway tile, drawn as an overhead sign gantry. A merge or split is a ramp whose joining
  road is another motorway side, with the ramp's side junction, taper and spacing but no fade to ordinary road, joining
  square on and still 2 lanes.
- Costs (user's lean, 2026-10-23): Street, Road and Motorway build at the same price per tile. A motorway already costs
  about twice a road per km, since each side is its own tile and every bridge and tunnel is built twice. Road tiles
  are cheap next to vehicles (a bus costs as much as 200 road tiles), so a premium would change no choice unless it
  made money the brake, and a motorway's real limits are about use.
- Ramps, merges and splits join either edge of a straight, the fast-lane side too (user, 2026-10-25: "i've seen
  this in my own city, one highway merges into the fast lane of another one. messy but exists"), so one road between
  parted sides can serve both. Only a median edge, where the sides touch, takes none, and sides laid on the wrong hand
  stay allowed. JGR forms a one-way side junction only on the kerb side, so the far side needs engine work.
- No ramp, merge, split, road end or bend within 2 tiles of a bridge head or a tunnel mouth on its approach side, since
  the tile before either narrows to its width (tunnels: user, 2026-10-25, keeping the bridges' rule).
- Town main roads turn the Street tiles they run along into Road, junction tiles included (user, 2026-10-23: "yeah
  turn them into road"). A one-tile street linking two parallel main roads stays Street, since no main road runs along
  it.

## Look

- Gemini repainted an in-game shot of shape A built from today's roads in 3 looks (2026-10-22, $0.20): `guardrail`,
  `concrete` and `green`. Picked `green` (user, 2026-10-22): dark asphalt, a grass median with shrubs and a guardrail
  each side. Changes asked for: lane dashes spaced like ordinary roads' centre line, darker asphalt kept, brighter
  guardrails, wider lanes and hard shoulders so it reads as a fast road, guardrails and markings round curves too, and
  the dark asphalt fading gradually into ordinary roads at ramps and ends.
- Each carriageway shows one-way arrows in each lane (user, 2026-10-22: "make it clear that each side of the motorway
  is one way"), one per lane about every 4 tiles (user, 2026-10-23: "i prefer the arrows to be more spread out").
  `look_green_arrows.png` in art/motorway/ is the pick.
- The arrows are drawn in code (user, 2026-10-28: "do the arrows fully in code after all. calculate everything with
  pixel perfection"), one shape on every level and sloped tile, so a carriageway's row of arrows no longer steps where
  level meets slope. They take no grain or worn paint, since OpenGFX's arrows have none ("if they don't do that, then
  obviously you don't do that either"). Their head is wider and longer than OpenGFX's, whose size drawn anywhere but
  its hand-drawn place blurs into a bar at normal zoom. A lane's middle is read from the painted lines, with the near
  lane as wide as the far one, since the guardrail standing on the near edge line hides it on many tiles and would pull
  the near arrows toward the median. On the slopes that tilt away from the camera any arrow lying on the road is only 3
  pixel rows tall at normal zoom. A bridge head's deck is narrower than the road, so its arrows narrow by as much and
  stay on the deck (user: the near one was "kinda slipping out of the road"). On the ramps rising toward the camera the
  bridge's front railing hides a corner of the near arrow, as it hides the near edge line.
- An arrow due on a tunnel mouth or on a ramp, merge or split tile moves to the nearest level one-way tile (user,
  2026-10-28: "let's close the arrows"), since on a junction tile it would cross the ramp's taper lines.
- The pieces are `cut_0` (user, 2026-10-23), cut from Gemini sheets at exact tile shapes, so Gemini's drift from a
  scene's layout matters only for the look. The motorway's guardrail runs along both edges of every bridge head and
  deck, whatever the bridge type, and every bridge, gantry and merge piece matches the plain tiles (user: "the motorway
  bridges look weird without railings. ensure consistency in all aesthetic senses"). The dark asphalt keeps its tone
  but takes OpenGFX's grain and worn paint edges, as the crossings do (user: "i like the darker tone but it looks a bit
  too perfect").
- The look is closed (user, 2026-10-23: "i like the way everything looks"), bridges included, so the carriageway keeps
  narrowing onto a bridge deck and there is no motorway bridge of our own.

## Taken unless the user objects

- An edge shows the median where a motorway tile running the other way lies beside it, and a shoulder with a
  guardrail anywhere else. Sides laid in either order are allowed.
- Street 50, Road 80 and Motorway 130 are our road set's road types. Towns build Street and their main roads in Road,
  and players alone build motorways. No depots, level crossings or trams go on one, and roads and railways cross it only
  by bridge or tunnel.
- No ramp, road end or parting on a sloped tile, and a straight tile between a bend and an ordinary road.
- A mix of edges with no piece is drawn plain. Guardrails stay in the ground sprites.
- A tunnel mouth keeps the road type's look, and the tile before it narrows as before a bridge head.
- A removal drag across a waypoint is refused ("remove it first"), and the bulldozer clears the waypoint and the
  motorway together. A waypoint never stands under a bridge, and no bridge goes over one, since the gantry would clip
  the deck.

## Built

- Slice 1 (jgrpp f6d45af, main b620f40, 2026-10-23): roadset v5's `MWAY` type, hidden from AIs, laid by one drag for
  both sides, with ramps, bridges and tunnels on the base road look. Read in building it: a ramp stays 3 tiles from
  another ramp and 2 from a bend, a road drag that would cross a motorway is refused whole, a motorway bridge head never
  stands on ordinary road, and a bend on a slope needs a levelled foundation. JGR sets one-way on bridge heads but not
  in tunnels or on bends, so a tunnel's or bend's direction is read from the one-way tiles at its ends.
- Slice 2 (jgrpp ead16b3, main c93ef34): roadset v6 adds `STRT` Street at 50 km/h, first in the Road menu, and makes
  the base `ROAD` Road at 80, so AIs and JGR's public roads build Road. The three types power each other, so every road
  vehicle runs on all three. Buses top out at 50, 80 and 100 (the fastest coach, so 130 went unmeasured). Without our
  road set both town picks fall back to JGR's, so ai4sets.sav keeps unlimited ROAD everywhere.
- Street out of the Road menu (user, 2026-10-29: "they look exactly like roads, and i see no point in having them in the
  construction toolbar"). Roadset v7 hides Street, so players and AIs build Road, towns still lay Street, and road or a
  stop added to a street tile keeps it Street. On a new 256 map, world generation laid 729 Street tiles and a grow of
  half the houses 3,100 more, and the Road menu lists Road and Motorway.
- Main roads over Street (jgrpp 5c8dfcb, 8bca9cf): Street tiles inside main roads drop from 40 to 21 on the sprawl map,
  and town shapes match the old build's tile for tile.
- Art: part A (main 0a8653d, 9 tries for $0.92) cut 98 pieces with `motorway_tiles.py`, each edge a median half, a
  shoulder with a guardrail, or the swing, taper, road end or ramp opening between them. Part A2 (main 5a7112c) added
  bridge heads, gantries, merges and the weathering, and main 05a193c filled the deck holes and took the median beside
  bridge heads from the plain median.
- Slice 1b and slice 3 part B (2026-10-23, jgrpp 7fe0603, 9f2e14c, 790160d, c34952d, 5b9d1ed, main 6a3eedb, 6c8dc99,
  9f11824, 3237fff, dd42ab2): sides laid by hand, merges, splits, gantry waypoints and their refusals, and the art in
  game from `motorway.grf` at `SPR_MOTORWAY_BASE`. The engine tells tile kinds apart by road bits: a straight has 2
  axial bits, a bend 2 corner bits, and a ramp, merge or split 3 bits, told apart by whether the joining tile is
  motorway and which way it flows. In the motorway_show scene buses made 1260 moves and none the wrong way, and walk
  zones stayed fresh after laying and removing sides. The sync test matched over 4 months, and the bench took 4.61 s
  for peeps against 3.0 s for stock. No save change.
- Follow-up (2026-10-25, jgrpp 4c81ff3, 6820e59, 76a5e66, f498524, 189877e, 0ecea8a, 9f7679d, b564421, 6116684, main
  6a322a7, 6981a6d, d52000a): towns, public roads and game scripts never join a motorway, a bend that would cut a
  joined road is refused, tunnel mouths keep the bridge heads' clearance, and fast-lane junctions take JGR's side
  junction state mirrored (`RCOWS_SIDE_JUNCTION_FAR`, motorway tiles only, no overtaking through them). Those states
  are saved in the map, so `XSLFI_PEEPS` v39 keeps older peeps builds from loading them. The slopes retry fixed the
  `edge_y_se_ne_S` hook. The scene ran 2285 bus moves with none wrong-way or stuck, and now fails on any changed
  console line. The sync test matched over 16 months, and the bench took 4.41 s against 3.10 s for stock.
- Sloped art in game (jgrpp f5e960f, c49b8a2, main 92a442c): sloped ramp tapers and bridge approaches from the
  `hills_x` and `hills_y` sheets (main d52000a, $0.21), 244 motorway sprites.
- Lane arrows (2026-10-26 to 2026-10-28, jgrpp b259c49, 91f10ce, 26a2dfc, 9f98f41): one sprite a tile holds both
  lanes' arrows, drawn on level and sloped tiles and on bridge head decks, so arrows keep the 4-tile spacing there.
  All 24 are drawn in code, and every lane's arrow sits within 0.025 px of its lane's middle at 1x and 2x, against 1 px
  for OpenGFX's flat ones. 268 sprites.
- Slope feet (jgrpp 50e4e02, 2026-10-28): Gemini rounds the near edge line's bend where a slope tilting toward the
  camera meets flatter ground, so that line crossed the lanes there and the cut drew it as a light grey stub beside the
  guardrail. The cut now drops light pixels from that corner of the lanes, and 4 pieces changed.

## Open

- Low, left as they are: a bend's clearance check misses junctions the same drag makes, the parting check misreads a
  bend the same drag makes, flat checks refuse straights on levelled foundations that would draw fine, a waypoint
  stops the bridge head's clearance scan, and removing tiles is never refused even when it leaves a parting on a slope.
