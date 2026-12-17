# Gemini art tools

Mockups, redraws, cuts and in-game checks of Gemini art. The test scripts are in [tools.md](tools.md).

- Thin lines stay whole only when one of Gemini's pixel blocks is one game pixel. At 2K and 16:9 that takes a guide
  canvas 320 wide, since a block is 8.6 picture pixels whatever the guide. Draw guide lines on whole pixels and sample on
  Gemini's own blocks, as `car_parks.py` does (`flat`, `Wall`, `on_blocks`). A 160 wide canvas gave broken lines.
- Mockups use `mockup_kit.py`: each tile's building on its own layer on plain blue, a multi-tile building through `Pen`.
- `gemini_draw.py <name> <count> [seedream]` (`OPENROUTER_KEY_FILE`) sends a mockup to Gemini 3.1 Flash Image, about 7
  cents a picture, or to Seedream when named, with the mockup's `style` picture as reference. Costs log to `$INDSETS_WORK/gemini_ledger.jsonl`, and
  `gemini_api.py` refuses a request that would leave the key's live OpenRouter credit under `CREDIT_FLOOR_USD`. Copy the
  pick to `art/<name>/gemini_picked.png`.
- `gemini_api.redraw` takes the model per call: `GEMINI` (above, about 0.07 USD at 1K and 0.10 at 2K) or `SEEDREAM`
  (Seedream 5.0 Flash, flat 0.018 USD, keeps a guide's outline better but draws plainer surfaces). Every new art round
  and mockup draws on Gemini (user, 2026-12-01: "starting to dislike seedream"). Tools whose cut was tuned to
  Seedream's framing (airport buildings and icons, cobbles, ships, the truck sign, flats, sand banks) keep it until
  their next round, which moves to Gemini.
- `tools/cargoicons/cargo_icons.py` draws and cuts the 32 cargo icons (docs/ui/cargo-icons.md).
- `art_sprites.py <name>` fits the grid, assigns pixels to tiles through `reference_mockup.png` and prints each cell's size and offset for the `.pnml`. A mockup's `filler_pixels` marks by hand where the picture draws filler over our tiles.
  - Pieces that stand apart on blue, such as the fish farm's pens, barge and shore base, set `apart=True` on the
    mockup. Each joined blob of the picture then goes whole to the tile it mostly falls on (`whole_blobs`). A
    piece Seedream drew bigger than its guide keeps its edge, and no strokes spill onto the next tile.
  - Its palette drops mint greens, so mint or pale green glass cuts into dark green blotches and beige streaks. Draw
    glass blue-gray (`BLUE_GLASS` in `civic.py`) in the guide and prompt.
  - Gemini draws a building taller than its guide when the guide is short for its storeys, and the cut gives the
    extra rows to the tile behind. Guides take about 7 px a storey.
- `quarter_tiles.py guide|draw|cut|preview|facings` draws town tiles in kind groups into `art/quarters/tiles/<group>/`, 1x1
  variants staggered two to a diagonal so none hides another. A 2K picture costs about 10 cents.
  - Gemini keeps a layout only on a dense guide drawn in the style picture's orientations. A sparse wide guide came
    back rescaled and turned.
  - Gemini redraws each piece at its own scale, from 1.03 times the guide (rows) to 1.75 (the hall). So `cut` fits the
    whole scene, then each piece by overlap with its guide shape, and drops flecks not joined to the piece. It prints
    each scale, warns when a fit ends on its search's edge, and counts the pixels each cell drops. The hall's fit
    ends on the edge since Gemini drew it an asphalt yard, and the works scene fit on it, which the piece fit recovers.
  - Gemini draws a line as thin as the guide's, and the cut catches a line under one game pixel wide only every other
    pixel, so a line meant to show, such as the pitch's, is a whole game pixel wide in the guide. Fences come back
    about head high whatever the guide and prompt ask, so a backyard fence reads low only by being pale.
  - `cut` also writes `houseset/src/quarter_sheets.pnml`, each sheet's path and cell height, since a recut can change
    the height the house set's sprite rows need.
- Palette trap: the palette comes from `art/bugfarm/bugfarm_sprites.png`, in the DOS palette, and the colour numbers in
  `gemini_cut.py` count in it. Some FIRS sheets use the Windows palette, where the same numbers are other colours, so a
  palette taken from one puts animated and company colours into the art.
- Every cut runs `gemini_cut.grain` after `quantise`, and greens come only from `GRASS_GREENS`. The user wants all art
  to carry the slight dither and noise of OpenGFX and ITL (2026-11-10). A smooth or bright flat area, such as a
  pitch on one green slot, jumps out of the map. `GRASS_GREENS` stops at grass's top shade (84, 91, 98), since one
  step above it the quarter pitch read pale, and OpenGFX's own stadium turf is darker than its grass.
  - Grain steps a colour to the nearest slot of its hue one shade up or down (`shade_steps`). A colour with no such
    slot, such as the saturated reds and oranges, steps to its neighbours on its palette ramp (`gemini_cut.RAMPS`).
    The grays 1-23 always step along their own ramp, since `shade_steps` moved a light gray to a lilac white.
  - Company colour grains along 198-205 (80-87 for the second colour), so recolouring still works. OpenGFX's own
    company colour pixels sit beside a one-shade neighbour 63% of the time and in a flat 3x3 block only 7%.
  - Whites (Lab lightness 90 and up, chroma under 15) take at most `WHITE_GRAIN` 0.2, since 0.35 read as speckle on
    a large white roof.
  - `grain(narrow=True)` counts a pixel flat when its four side neighbours are drawn and it matches one above or
    below and one beside it, so one-pixel lines stay as cut. A ship's parts are too narrow for the 3x3 block test,
    which reached 0 to 1% of their pixels.
  - `toned` lowers Lab lightness above 50 and chroma above 40, bringing them closer to the base set's range.
    Seedream painted decks and tanks near pure white and containers near neon, where FISH's ships and OpenGFX's
    industries top out near lightness 75 with almost no white (user, 2026-11-20). The ship cut
    (`quantise(match_base_set=True)`) and the port pieces (`airport_art.MATCH_BASE_SET`) use both.
  - Only nearest-colour picks and port whites read toned colours. Company colour and glass keep the picture's own
    lightness. Toning them took the top two company shades off the boats, and OpenGFX gives those shades 11% of its
    company pixels. Port whites map onto grays 7 to 12 (`BASE_GREYS`). On `WHITES` the toned lit and shaded faces
    all fell on slot 10.
  - `uv run tools/industrysets/regrain.py <sheet>...` grains a committed sheet in place, seeded by its name, where a
    recut would change colours an older cut picked. The store, civic, quarter and industry sheets went through it
    (2026-11-19), except the restaurant terrace, which `terrace_sprites.py` builds from the restaurant sheet. The yards grain in `tools/roadset/yard_sprites.py`, at the paint zoom, so 4x is 2x doubled.
  - The 3x3 test never reaches building art drawn in 1 and 2 pixel stripes (siding, ribs, roof sheets), and a step
    under 5 in lightness (yellow 190 to 51) does not show at game size. So our industry sheets still read smooth
    beside FIRS (user, 2026-12-02). Of the neighbouring pixel pairs inside a sprite that are not an edge (Lab
    distance under 25), 0.45 to 0.71 looked alike (under 3), where FIRS has 0.30 to 0.44 and OpenGFX's industries
    0.28. `gemini_cut.visible_grain` takes the narrow test, steps walked out to `VISIBLE_JUMP` 5, share 0.5 and 0.35 on
    whites (the polytunnels stayed smooth at 0.2), which brought them to 0.31 to 0.37. `regrain.py` runs it, so a
    recut industry sheet takes a regrain after. The sand bank's cut runs it on its sand slots and ends at 0.52, since
    its pale yellow 197, a sixth of the bank, has no sand slot within a step of it.
  - The store sheets take `regrain.py --store` (user, 2026-12-02), at `STORE_SHARE` 0.35 and 0.25 on whites, since
    they stand among town houses (OpenGFX's at 0.50). It took them from 0.42-0.74 to 0.30-0.52, median 0.42. A recut
    store sheet takes it after its cut.
- Line window icons: `tools/lineicons/line_icons.py` makes `media/baseset/line_icons.grf`. `guide` draws the sheets
  (`freight`, `times`, `views`), `draw <sheet> <count> <work dir>` asks Gemini, then copy the pick to
  `art/line_icons/<sheet>.png` and run `cut`, `check` (blind reader sheet at game size, stock icons mixed in) and
  `grf <jgrpp dir>`.
  - Put 2 to 4 icons on a sheet that they nearly fill, on blocks of 28 pixels or more. Gemini then keeps the guide's
    grid exactly and the cut reads one pixel per block. On 16 pixel blocks with 8 icons it drifted off the grid and
    lost the clock hands, and 2 icons on a mostly empty sheet came back too big.
  - The clocks and the bar chart are earlier drawings (user, 2026-12-16). The new clocks' pale rims faded into the
    button and the new chart looked washed out. `cut` skips them (`KEPT`).
- Road vehicles: `vehicles.py` mockups draw two or three vehicles as boxes in the five views a mirror cannot make, at game length in eighths of a tile (`LENGTHS`). `guide` adds the bus as a size reference the cut skips, since without it Gemini drew light trucks as long as the bus.
  - Options of one vehicle are named `<vehicle>/<option>` (`big_bus/modern`), with art in that folder and the sheet
    named after the option. A cut-only option (`source`) has its plain option's scene with some parts `white`, so its
    cut reuses that option's picture and reference mockup, and `gemini_draw.py` refuses to draw it.
  - `vehicle_sprites.py <name> [picture] [scale]` cuts the pick into `<name>_sprites.png`, `sprites.json` and a preview. It moves a shortened vehicle's turn views forward, since the engine draws them back by half the shortening. Body paint maps onto the company ramp, a `white` part onto the grays.
    It grains with `gemini_cut.grain_steps` at the building share, company colour along 198-205. At 0.35 our sheets'
    flat share (0.002 to 0.031) and speck share (a pixel whose two opposite neighbours match each other but not it,
    0.07 to 0.22) sit around OpenGFX's own road vehicles' 0.012 and 0.15, and 0.12 left their bodies smooth beside them.
  - `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run vehicle_game.py <work dir> [proof dir]` checks the art in
    game in seconds, with `vehicleset/` built and an X server started. The `VehShow` AI (`vehicle_game/layout.nut`)
    builds a pose grid and buys the vehicles, then the start script poses and shoots each at normal zoom. Each part's
    palette indices must equal its sheet's sprite. It writes the proof pictures under `art/` and exits 1 on a wrong
    view, picture or capacity, or a vehicle bought outside the roster.
  - Trams pose in the grid on plain road, since tram track's overhead wires draw over them, and line up on track in a third strip. Road Hog's second company colour (80 to 87) checks as red, the colour VehShow sets.
  - `PEEPS_BINARY=<frozen build> uv run vehicle_line.py <work dir> [months]` runs headless in seconds. The `VehLine` AI
    gives each vehicle of the set a straight road or tram line, in columns of 16, with stops `L<n>A` and `L<n>B`, which
    month scripts supply by name (`peeps_supply`). Each vehicle full loads at A and unloads at B. Exits 1 unless every
    vehicle filled to the generator's capacity and emptied at B, and its purchase figures match the generator and
    figures.py.
  - `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run train_line.py <work dir> [months] [proof dir]` checks
    `trainset/` in about two minutes. The `TrainLine` AI buys each item alone for its figures and refits, then gives
    each design train a straight line with stations `L<n>A` and `L<n>B`. Each fills at A and empties at B. The end save
    then loads in the GUI for the purchase list, each line's depot window and the map, into `art/trains/ingame_*.png`.
    Exits 1 on anything sold outside the roster, a figure or refit off the generator's, a price or running cost more
    than half a factor step off figures.py, a train whose running in play is not its cars', a unit that takes a wagon or
    refuses its own kind, a locomotive that leads a unit, or a train that never filled and emptied. It also times each
    engine to its top speed on 240 tiles of flat straight track with half, its figure's and double its train, and runs
    two small games through the `TrainIntro` AI for the L0's sale date.
  - `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run craft_line.py <ship|air> <work dir> [months] [proof dir]`
    checks `shipset/` or `aircraftset/` the same way, in two or three minutes. The `CraftLine` AI builds each item's
    line on cleared land: a canal between docks on raised end tiles with a depot off its middle, or two airports 40
    tiles apart, commuter ones or city ones for a big plane. It runs with a permissive town council, since a town allows
    only a few airports. A ship check deepens the whole map to 20 m a month before the first supply and starts its
    ships then, since a canal's 4 m stops every ship deeper than 3.5 m and a ship sets its load cap at its first stop.
    Proof pictures go to `art/ships` or `art/aircraft`. It also fails on a plane whose size differs from figures.py's
    `city_airport`.
  - `line_shots.py` holds what both line checks share: the run dir, the AI log, and the GUI shots of the end save, driven
    by xdotool on a 1280x1024 X server, which both checks ask for before they start.
