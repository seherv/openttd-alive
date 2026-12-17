# Port art

The modern port's art: quay and pier decks, the four terminal pieces and the toolbar icons, all in `port_art.grf`,
which jgrpp loads at `SPR_PORT_ART_BASE` after the depot art. The code that draws them is in
[ports-code.md](ports-code.md) Terminals. Tools live in `tools/ports/`, art in `art/ports/`.

## Slots

- `port_grf.py --jgrpp <dir>` writes `media/baseset/port_art/` (sheet and nfo) and `port_art.grf` through grfcodec.
  `slots()` and the `SPR_PORT_ART_*` and `SPR_PORT_ICON_*` names in `table/sprites.h` change together: the terminal
  ground, a quay deck per water side, the SE and SW walls, the pier root and the pier on piles per axis, the pier's
  tip face per axis, each terminal kind's four fronts in `DiagDirection` order, then the six icons.
- Every cut keeps the airport pipeline's OpenGFX grain, and greens stay in `GRASS_GREENS`. `port_art.py` sets
  `MATCH_BASE_SET`, which tones the pieces toward OpenGFX and grains them with the narrow flat test
  ([tools-gemini-art.md](tools-gemini-art.md)).

## Terminal pieces

- `port_art.py` runs `airport_art.py`'s stages (guide, draw, pick, polish, cut) on `port_pieces.py`'s sheets, with
  art/ports/ as the folder. Each guide sketches its pieces in game coordinates, so a piece keeps to its tile. A
  `front_<front>` sheet gives the silos, tanks and hall, and a `crane_<front>` sheet the crane alone.
- A ship crane's boom reaches over its quay tile and 4 units past the water's edge, over a moored ship's deck
  (`BOOM_REACH` 20). A viewport redraw collects tiles one screen column past its edges, so a reach of 21 or more
  units cuts the boom off where only the water under it redraws. The se and ne cranes come from the mirrored sw and
  nw picks (`CRANE_MASTERS`).
- Every piece's company colour cuts and grains on the ramp's middle, slots 199 to 203 (`MIDDLE_COMPANY`). Seedream
  paints magenta pale pink, and the ramp's light end read cream on an orange company's crane. A remap after the
  grain merged shade steps and hid the grain on lit faces.
- Each crane sheet takes a Gemini polish over its pick (`port_art.py polish crane_<front> <tries> <work dir>`,
  `CRANE_POLISH_PROMPT`), and the cut reads `polished.png` over `picked.png`. Seedream painted the crane flat magenta
  with a black outline, which cut to lone dark specks (user, 2026-11-19: "completely shadeless"). The polish shades
  the steel from plum to bright magenta and draws bracing only as lines on the faces, since tries that added braces
  across the leg gaps or a frame over the boom made the four sides differ.
- Polish sw and nw first: se and ne get their master's polish mirrored as a third picture (`CRANE_POLISH_MATCH`).
  Without it, 1 of 10 se tries passed, and that one had X braces the sw crane lacks. With it, every se try copied
  the sw containers' colours (about 30% colour change) and sat about a pixel off (overlap 0.90). The cut's
  registration absorbs the pixel and the copied colours suit a mirrored view, so se's `polished.png` is try 12,
  taken by hand after a game-scale check, and fails `check`.
- The look (user, 2026-11-19): a gantry crane over colourful containers, cream silos with a conveyor to a loader,
  white tanks in a bund with a pipe, a glass hall with a teal front. Crane legs, the conveyor, the pipe posts and the
  hall's roof stripe are company colour.
- Glass cuts to the teal ramp 154 to 161. The engine lights it at night only on the passenger hall's 4 sprites
  (`NightSpriteKind::PortGlass`), since the crane's teal containers share the ramp. Red containers keep red slots.
- The cut greys a hall's glass pixel with fewer than 3 glass neighbours, since a stray on a roof rim or base strip
  glows at night as a thin line (`without_stray_glass`).
- Art heights in world units: cranes 42, silos 33, tanks 15, hall 17 (`DOCK_TERMINAL_HEIGHTS`). A bridge needs the
  levels above them that `DOCK_TERMINAL_LEVELS` gives. The boom needs 6 levels over the two tiles in front, since
  the ne and nw booms rise a few pixels past 5 (`CRANE_BOOM_LEVELS`, `CRANE_BOOM_TILES`).

## Decks

- `port_decks.py` draws the decks in code on tile-periodic concrete grain, as the airport paving is, so tiles join
  cleanly: a yellow edge line and black bollards along each water side, a wall with black fenders under the SE and SW
  edges the camera sees, and a pier deck on steel piles a level over the water.
- A wall's face reaches one unit over the deck's height, since the deck's last pixel row lies a unit inside its edge.
  Without it a 1 pixel line of water shows between them.
- A pier's end face is its own sprite, drawn only at the tip, since between two pier tiles it would show across the
  next deck.
- `port_scene.py <out.png>` composes four small ports from the cut sprites, one per front, at normal zoom over 2x, for
  a game-scale check of joins before a build.

## Toolbar icons

- `port_icons.py` runs `airport_icons.py`'s stages (docs/sets-airport-icons.md Toolbar icons) with art/ports/icons/ as the
  folder. The crane's guide is a pick from a Seedream sheet. The other five are code-drawn (`port_icon_shapes.py`),
  since the sheet picks read as a building, a slab, a lighthouse and a bollard.
- Blind reads at game size: readers gave the stock dock icon 1 or 2 of 5, so few icons score over 3. Cream silos
  read as rolled paper, so they are ringed grey steel. Shrunk shapes blur at 20 px, so the tanks and terminal are grid
  layouts placed pixel by pixel like the airport's (`LAYOUTS` in `port_icon_shapes.py`).
- What the readers taught (2026-11-19, readers A and B, the stock dock in brackets): a cluster of small white tanks
  reads as barrels, sacks or a crowd (A 1, B 2 [1, 1]), and round tops as buoys. A hall beside a small ship reads as a
  harbour office (A 2, B 2 [2, 2]). A ferry with water in front and the hall squeezed reads as a ship or a ship depot
  (A 3, B 3 [2, 1]). Grey upright silos read as storage tanks once the tanks stopped reading as anything.
- The guide that read: two big squat tanks, white walls and a grey flat roof in a dark rim, on a sand bund with a
  company pipe. It also had a big white ferry with dark window rows and a red funnel in front of a low glass hall
  under a company roof band, with a gangway to her deck. Its Seedream redraw read "oil or storage tanks" (A 4, B 4)
  and "harbour office or passenger terminal", "port office or terminal building" (A 2, B 2). The stock dock scored
  A 2, B 2. No icon was named as another. Two Gemini restyles read the tanks as stacked discs (2 to 3) and the
  terminal as an office or a ship.
- The pick (2026-11-19, `RESTYLES`): `restyle_a.png` for the quay, pier and crane, `restyle_e.png` for the silos,
  `redraw_f.png` (the Seedream redraw) for the tanks and terminal. The style reader gave the set 3 of 5: flatter,
  brighter and less grainy than the stock icons, the terminal the whitest of the set.
- Art spend for the whole set, pieces and icons: 1.21 USD (Seedream 0.018 a draw, Gemini 0.069 a restyle), 0.18 of it
  the ship cranes and 0.38 the tank and terminal redraw (6 draws, 4 restyles).
- The dredge button (2026-11-22) came after the six, so its candidates run the stages on their own sheet,
  art/ports/icons/dredge/ (`port_icons.py dredge guide|refine|restyle|check`). Its hull is red, since a company
  coloured one sinks into the water under a blue or green company. `dredge check` lines the candidates up with the six
  and two stock controls, the dock and lower land.
- Three guides at game size, two readers a round. A hopper dredger on water read as a red block, a crane or a dock (2,
  2). A small dredger on a cut water block read as a platform, a quay or a terminal (2, 2). A water cube cut to its
  sand bed with an orange down arrow read as "blue cube with an orange down arrow", dredge 3 and lower land 3. After a
  Gemini restyle both readers named that cube dredge, at 2, and a third pair read the shipped pixels as "blue water
  square with an orange arrow pointing down", dredge 4 and 4. The stock dock scored 2 to 3 and read as a quay or a
  pier, and one reader took stock lower land for dredge.
- The pick, `DREDGE_PICK`, is the cube of `dredge/restyle_a.png`. The style reader gave it 4 of 5 against 3 for the flat
  Seedream redraw, its grain closer to the stock icons, the orange arrow the loudest colour in the row. Two restyles of
  the restyle turned the water grey. Spend 0.36 USD (5 Seedream draws, 4 Gemini restyles).
