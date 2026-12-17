# Airport art

The art of modular airports: code-drawn paving and taxiway strip, and generated terminals with jet bridges and
tower, hangars, the fuel farm, the apron bus and the pushback tug. Markings, lights, the windsock and the build marks
are code-drawn in `airport_marks.grf`
(`tools/airport_marks/airport_marks.py`), so this art carries none. The engine loads it as `airport_art.grf` at
`SPR_AIRPORT_ART_BASE`. The look is a European regional airport of 2020, no signs. The buildings are muted oak timber
between white steel columns under white standing seam steel roofs, with sea green glass. Company colour paints the roof
stripe, the jet bridges, the tower's ring, the hangar doors and the fuel tank bands. The paving is pale concrete and
grey asphalt.

## Files

- `tools/airport/airport_pieces.py`: guide geometry (terminal, tower, jet bridge, hangar, fuel farm),
  each sheet's pieces, layout, canvas and prompt text, in `SHEETS`. The look block (`TERMINAL_LOOK`, `HANGAR_*_LOOK`,
  `FUEL_FARM_LOOK`) is the one place the buildings' look is worded. `POLISH_PROMPT` is the optional polish's prompt.
  A sheet's `master` names the pick it is drawn to match (Masters below).
- `tools/airport/airport_paving.py`: the grounds and the taxiway strip's layers (Paving below), and
  `airport_paving_scene.py`, its check: a test airport's strip and lines on grass, each tile's layers picked as the
  engine picks them.
- `tools/airport/airport_art.py`: `guide`, `draw`, `pick`, `polish`, `check` and `cut`, usage in its docstring. Each
  stage's model is a constant: `DRAW_MODEL`, `POLISH_MODEL`.
- `tools/airport/airport_vehicles.py`: the tug and apron bus through the vehicle set's mockup and cut tools
  ([sets-vehicles.md](sets-vehicles.md)), `draw <count>` and `cut [picture]`, grained as the road vehicles are.
- `tools/airport/airport_scene.py`: game scale checks composed from the cut sprites on OpenGFX grass, at normal zoom
  over 2x: `tiles` (each paving ground 4 by 4), `sides` (a 6 tile terminal row of each side), `scene` (a small
  airport). `sides` and `scene` show the company parts in dark blue, red and yellow side by side.
- `tools/airport/airport_grf.py`: writes the sheet, nfo and grf in slot order and prints the slots.
- `tools/airport/airport_icons.py`: the toolbar's six icons (Toolbar icons below), `draw`, `guide`, `refine`,
  `restyle`, `check`, `cut` and `preview`, usage in its docstring.
- `art/airport/<sheet>/`: `mockup.png`, `picked.png` (the picked drawing), `polished.png` when a sheet was
  polished, the cut. Sheets: `terminal_{se,sw,nw,ne}`,
  `buildings` (hangars ne, sw, nw and the fuel farm), `hangars_y` (hangar se). `art/airport/vehicles/` holds the
  vehicle pick and `vehicles_sprites.png` with its `sprites.json`. `art/airport/paving/` holds the code-drawn grounds
  and strip. `art/airport/icons/` holds the icon picks: `sheet_a.png` (the hangar), `guide.png`,
  `redraw.png`, the restyles `RESTYLES` names and the cut, `icons.png`.

## Regenerate

All commands run from `tools/airport/` with `OPENROUTER_KEY_FILE=~/.openrouter_key` for the paid ones. `INDSETS_WORK`
is the scratch folder the industry art tools use (OpenGFX decode, tries). `AIRPORT_ART=<dir>` points `airport_art.py`,
`airport_scene.py` and `airport_grf.py` at a copy of `art/airport/` for trials, but not `airport_vehicles.py`, and
`airport_grf.py` then builds the copy into `jgrpp/media/baseset` unless given `--out`.

The whole building set, after the look block changes, on Seedream alone:

1. `uv run airport_art.py draw all 3 <dir>`: three drawings of each master sheet (`terminal_se`, `terminal_nw`,
   `buildings`) in `<dir>/airport/`, 0.018 USD each, each printed with its overlap with the guide. Costs go to
   `<dir>/gemini_ledger.jsonl`. After picking those, draw `terminal_sw`, `terminal_ne` and `hangars_y` the same way.
2. Look at each try at game scale and `uv run airport_art.py pick <sheet> <dir>/airport/<sheet>_<n>.png` the one with
   the right layout: a hangar's big door only on the views that show it, a glazed company coloured bridge per block
   reaching the right way, the tower on the end nearer the viewer, an overlap near 0.95. Draw more of a sheet when
   none fits: a try drawn over 1.3 times the guide registers badly.
3. `uv run airport_art.py cut`, then the checks below, then `uv run airport_grf.py`.

Optional, for a sheet whose surfaces read too flat: `uv run airport_art.py polish <sheet> 3 <dir>` has Gemini polish
the pick, 0.10 USD a try, until one passes the polish checks, and copies it to `polished.png`, which the cut takes
over the pick. A new pick drops it.

- Recut from the picks: `uv run airport_art.py cut` (every building sheet, which must be cut together). Recut the
  vehicles: `INDSETS_WORK=<dir> uv run airport_vehicles.py cut`.
- Paving: `uv run airport_paving.py` writes `art/airport/paving/` (sheet, layout, preview), and
  `INDSETS_WORK=<dir> uv run airport_paving.py scene <out.png>` draws its check.
- Check: `INDSETS_WORK=<dir> uv run airport_scene.py tiles|sides|scene <out.png>`, judged through `tools/peek.py`.
- The grf: `uv run airport_grf.py` writes `<jgrpp>/media/baseset/airport_art/` and `airport_art.grf`. `--jgrpp <dir>`
  picks a worktree, `--out <dir>` writes elsewhere. It stops and names any slot not cut yet.
- A changed guide changes the cut's registration, so after editing `airport_pieces.py` redraw that sheet, never recut
  an old pick against a new guide.

## Models

- Seedream 5.0 Flash (`gemini_api.SEEDREAM`) draws a building sheet from the guide: flat 0.018 USD, 2560x1440 at
  16:9, `modalities` `["image"]` and an `aspect_ratio` only. It keeps the guide's silhouette (overlap 0.94 to 0.98)
  but its details vary between tries.
- Gemini 3.1 Flash Image (`gemini_api.GEMINI`) polishes a pick on request: about 0.10 USD at 2K. Of 14 polish
  calls on the oak look, one came back with words only and 3 of 13 pictures passed the checks. The rest recoloured a
  tower, greyed roofs, added ground, lightened the background or moved magenta. Drawing from the guide it
  overdraws by 20 to 40 percent, so it never draws a building sheet itself.
- `gemini_api.redraw` takes the model per call, and `gemini_api.request` holds each model's request shape and
  cost estimate.

## Masters

The four terminal sides drawn alone came back as four buildings: one big skylight a block on one, rows of small ones
on another, the stripe in a different place on each. So a side is drawn with another side's pick as a third picture
(`Master`), and the `*_MATCH` text lists what must match in counts: one round skylight a block, the stripe a third in
from the landside edge, one gate door a block on the airside, one canopy a block on the landside, three oak panels on
the end wall.

- `terminal_se` is sw's master. `terminal_sw` gets it mirrored left to right, which is the sw view with the light
  from the wrong side, and the text says so. Every master is sent mirrored.
- `terminal_nw` shows the other face, so it draws from its guide alone. `terminal_ne` gets the nw pick mirrored.
- `polish` sends a follower the master's polish mirrored the same way (`POLISH_MATCH`), and stops when the master
  has none, so polish the master first. A master polished again leaves its followers' polish stale, so redo theirs.
- Every terminal guide paints what the text pins, since Seedream follows the guide over the words: the stripe a third
  in from the landside (`STRIPE_A`), a flat glass skylight a block (`SKYLIGHT_A`, `SKYLIGHT_U`) and the end wall in
  `END_PANELS` oak panels between white columns. They are colour only, so they never move a cut's registration.
- `hangars_y` gets `hangar_sw` cropped from the `buildings` pick (the `piece` field, `MASTER_MARGIN` round it) and
  mirrored.
- Pick by layout first, then by likeness to the master. Draw 4 tries of a sheet with a master: one or two keep the
  guide at overlap 0.91 to 0.97, and the rest copy the master's layout instead (overlap 0.55 to 0.9).
- Pick the try whose roof stripe runs straightest. One that bends by 0.4 guide pixels between blocks stepped a pixel
  where the end tile meets a mid tile, and 0.25 or less joined cleanly.

## Polish checks

`polish_faults` compares a polish with its drawing and refuses it when:

- the background strays from pure blue on more than 5% of the drawing's background (one try came back light blue).
- the outline overlap at 2x game scale is under 0.95.
- the magenta area changes by more than 15% or overlaps its old place under 0.8 (lost stripes), or magenta shows up
  where the drawing had almost none (under 1% of its shape).
- at half game scale more than 10% of the pixels not magenta in the drawing move over 25 in Lab (a green tower,
  yellow glass, pink roofs, a container painted magenta), or more than 3% lose their colour (a sand pad gone grey).
  The drawing's magenta is left to the tests above, since shading it is what the crane polish is for
  (docs/sets-ports.md).

The thresholds sit between the trial pictures judged good and bad. `check <sheet> <drawing> <polish>` runs them alone.

## Cut

- Each building sheet registers its picture to its guide per group (`quarter_tiles.register`), samples it down
  at 1x and drops the background. Each drawn pixel goes to the nearest piece whose guide shape, grown by its
  `reach`, claims it, front pieces first. Terminal mid and end tiles fill pixels their neighbours hid
  (`fill_hidden`). Specks under 6 pixels are dropped.
- Each pixel takes a material by Lab hue and chroma (`materials`): magenta is company colour, teal to cyan is glass,
  pale low chroma is neutral (white steel), warm hues are warm. All building sheets cut in one run. Each
  material's mean on a sheet moves toward its mean over all sheets, by half the lightness gap and at most 6 in a and b
  (`TONE_HUE_LIMIT`). So four sides drawn apart match, and no sheet's ochre turns toward another's clay.
- Company colour maps by lightness onto 198 to 205, glass onto the sea green ramp 96 to 103 and neutral (white
  steel) onto `WHITES`, the light greys 10 to 14 under the warm white 169 and pure white 15. Each keeps its light and
  shade, so a lit roof mixes the two whites and a shaded slope steps one light grey down. The cream ramp 35 to 39 in
  `WHITES` made every roof read as sand. Neutral means any low chroma colour over Lab L 50 (`NEUTRAL_FLOOR`), so a
  mid grey door or pipe cuts to a light grey. The rest quantises over `BUILDING_SLOTS`, which keeps only the dark greys and leaves out white,
  the bright reds and pinks (167 and 168 turned white roofs peach), blues, purples, placeholders and animated
  colours.
- Each of the four parts grains apart (`gemini_cut.grain`), so grain never swaps a pixel out of its part's slots.
  The ramps grain along their own order (`gemini_cut.ramp_steps`). No slot sits close enough to 169 in hue for
  `shade_steps`, and Seedream's white roofs came out as one flat slot. Whites grain at the white share
  ([tools-gemini-art.md](tools-gemini-art.md)).
- The cut prints each sprite's size, offsets and share of company and glass, and warns when a jet bridge has under 5%
  of either, since it then reads as a plain box.
- Sprites are normal zoom only. Every building sprite's offsets count from the tile's north corner at ground level,
  grounds sit at (-31, 0). Vehicle offsets count from the vehicle's position as the vehicle sets' do.

## Paving

- Drawn in palette slots on tile-periodic grain (`gemini_cut.grain`), so tiles join with no seam and need no picture.
  Runway: grey slot 3, the motorway's asphalt. Taxiway: slot 4, one step lighter. Apron (stands, hangars, the fuel
  farm): concrete in slot 10 with 30% pale stone (37) and faint slab joints every 4 units.
- `terminal_ground_<side>` is apron with a stone forecourt `LANDSIDE` units (16 a tile) wide on the landside edge, the
  edge opposite the side, behind a kerb line.
- The strip: shapes in tile units (`strip_layers`), each sampled 4 by 4 a pixel and cut where coverage passes a
  threshold shared by every layer, so stacked layers union with no seam or double edge. Every layer carries the same
  taxiway texture. Layers: hub, arm, curve, fillet, fill, flare, band, bend onto a diagonal piece, diagonal half by
  track and edge, diagonal cap (the engine's choice: [airports-look.md](airports-look.md) Taxiway strip).
- `airport_grf.py` trims each layer to its painted pixels.

## Slots

`slots()` in `airport_grf.py` fixes this order. Sides and doors go in `DiagDirection` order, views in `Direction`
order. Sizes are width x height at normal zoom, offsets as above.

| Slot | Sprite | Size | Offset | Kind | Direction |
|---|---|---|---|---|---|
| 0 | apron | 64x31 | -31, 0 | ground | concrete under a stand, hangar or fuel farm |
| 1 | runway | 64x31 | -31, 0 | ground | asphalt, both axes |
| 2-5 | terminal_ground_{ne,se,sw,nw} | 64x31 | -31, 0 | ground | under a terminal tile, by its stand side |
| 6-9 | terminal_ne, terminal_end_ne, tower_ne, jet_bridge_ne | 56x46, 56x46, 24x41, 31x20 | -27,-16; -27,-16; -7,-30; -29,-7 | building | stands NE |
| 10-13 | the same for se | 56x46, 56x46, 20x39, 35x27 | -27,-15; -27,-15; -20,-31; -13,-15 | building | stands SE |
| 14-17 | the same for sw | 57x46, 56x46, 20x40, 35x27 | -29,-15; -29,-15; 0,-32; -22,-15 | building | stands SW |
| 18-21 | the same for nw | 56x47, 56x47, 24x40, 29x19 | -29,-16; -29,-16; -17,-29; -2,-7 | building | stands NW |
| 22-25 | hangar_{ne,se,sw,nw} | 57x45, 56x45, 57x45, 57x43 | -28,-14; -28,-14; -28,-14; -28,-13 | building | door |
| 26 | fuel_farm | 56x33 | -27, -3 | building | one look for every direction |
| 27-34 | tug_{N..NW} | 8x8 to 17x10 | printed by the grf tool | vehicle | 8 views |
| 35-42 | apron_bus_{N..NW} | 10x17 to 30x11 | printed by the grf tool | vehicle | 8 views |
| 43-46 | runway_{upper,lower,left,right} | 64x31 | -31, 0 | ground | runway half under a diagonal piece |
| 47 | taxi_hub | trimmed | printed | strip | the middle |
| 48-71 | taxi_{arm,curve,fillet,fill,flare,band}_{ne,se,sw,nw} | trimmed | printed | strip | 4 each, curves by frame |
| 72-79 | taxi_bend_{side}_{left,right} | trimmed | printed | strip | onto a diagonal piece |
| 80-95 | diag_{track}_{0,1}_{straight,bend} | trimmed | printed | strip | by track, edge (lower first), neighbour |
| 96-99 | diag_cap_{track} | trimmed | printed | strip | a diagonal dead end |
| 100-105 | icon_{runway,taxiway,terminal,stand,hangar,fuel_farm} | 20x20 | 0, 0 | icon | in `AirportPiece` order |

106 sprites in all. `uv run airport_grf.py --out <dir>` prints each slot's exact size and offsets.

## Toolbar icons

The six toolbar icons are in [sets-airport-icons.md](sets-airport-icons.md). Read it before changing them.

## Defaults picked

- A terminal tile is a mid piece or, on the row's end nearer the camera (the larger X for a row along X, the larger Y
  for one along Y), the end piece with the tower on top. One tower a row.
- Each stand at a terminal carries one bridge reaching from the terminal over the stand's terminal half, where the
  plane's nose parks. A remote stand is plain apron.
- Buildings carry no ground: the engine draws a paving ground under each.
- The fuel farm has one look for every direction, since its tanks show no front.
- The buildings, the tug and the bus are painted in company colour (palette 198 to 205), as the vehicle sets' buses
  are. Building glass uses only sea green 96 to 103, which lights at night.
- The tug is half a tile long and centred on its position like the bus, so it parks behind a stand as a prop.
- The airport keeps the plain cut, with `MATCH_BASE_SET` off (user, 2026-11-20: "plain airport is better"). Two
  toned tries, one with lighter grain, greyed the roofs and walls toward the apron, and the first one's grain was far
  too strong. The ports set it ([sets-ports.md](sets-ports.md)).
- The style picture is the warehouse alone, cropped from `art/quarters/by_age/try_1.png`, so the models copy its pixel
  art technique and nothing else.

## Magenta key and glass contract

- The prompts ask every company coloured part as "airline colour (magenta)", pure #FF00FF shaded. The cut keys it by
  `r - g > 60`, `b - g > 60`, `r > 0.55 b`, so the look text must name magenta for every company part and use it
  nowhere else.
- Dark plum counts as magenta too: Lab lightness under 45, chroma over 12, hue 312 to 355 (`COMPANY_DARK_*`). A
  Gemini polish draws company edges in plum such as (64, 0, 48), which the channel test missed and the cut turned into
  dark specks. Pure blue sits at hue 306, so its blend into a dark edge stays out. Plum at chroma 25 or under counts
  only within 2 pixels of bright magenta (`COMPANY_DARK_ALONE`, `COMPANY_DARK_REACH`): away from it, that is a grey
  with a purple cast, such as (79, 57, 73) between two containers or a red container's dark lower edge.
- Glass is asked as teal or sea green, never blue, since blue drops out as background. It cuts to 96 to 103, and
  nothing else on a building uses those slots (`BUILDING_SLOTS` leaves them out). This is a contract with the engine,
  which lights airport windows at night by those slots. House glass is 132 to 138 (`IsGlassPixel` in
  `night_lights.cpp`), so no airport building uses 132 to 138 either.
- 154 to 161 reads blue in game and is the light blue company ramp, so glass there matched a light blue airline's
  stripes pixel for pixel.

## Gotchas met

- Given the whole quarter picture as style, Gemini copied its houses, gardens and a football pitch into the sheet.
  The crop and blank in `airport_art.py` (`STYLE_CROP`, `STYLE_BLANK`) leave the warehouse alone, and the building
  prompt asks for its technique only, not its grey colours.
- A sparse sheet comes back rearranged and rescaled, so each sheet keeps its pieces close on a small canvas: one
  terminal row a sheet, buildings 3 over 2 at fractional tiles.
- A master outweighs the guide and the text: Seedream copies what it shows where it shows it on screen. Sent the
  airside se pick, nw put the glass wall and bridges on its landside front, and kept the stripe at se's place on
  screen, the airside third once turned round, even when the guide drew it on the landside third and the text said
  so. Sent only se's tower, 3 of 4 nw tries still grew bridges on the front. Turning a picture 180 degrees is no
  image transform, so the far side draws alone and only mirrors take a master.
- Asked to edit an older pick of the same side, Seedream returned that pick almost unchanged.
- Hangar doors came out on the wrong face. Gemini put one on the lit end twice, so hangar se comes from its own sheet
  (`hangars_y`). Seedream often paints the big door on a view that shows none, so the text says "this piece shows
  NO big door" there. The `ships` list of each sheet names the pieces its cut keeps.
- Asking Seedream for shading ("a step darker", "white as a pale warm cream") drew cross stripes and peach roofs, and
  asking the polish for "pale warm cream white, never grey" turned roofs pink, a tower green and lost the stripes. The
  polish prompt only names each colour area to keep.
- Grey and bright red slots let a clay or white roof cut grey or candy pink, hence their absence from `BUILDING_SLOTS`.

## Known defects

- The aircraft set's planes overhang a 1 tile stand, so neighbouring stands' wings cross and a parked plane covers
  part of its bridge. That is the planes' scale, not this art's.

## Wiring (the engine side)

- `table/sprites.h`: `SPR_AIRPORT_ART_BASE` after the marks, `AIRPORT_ART_SPRITE_COUNT = 100`, a name per group
  (`SPR_AIRPORT_ART_APRON`, `_RUNWAY`, `_TERMINAL_GROUND`, `_TERMINAL`, `_TERMINAL_END`, `_TOWER`, `_JET_BRIDGE`,
  `_HANGAR`, `_FUEL_FARM`, `_TUG`, `_APRON_BUS`, `_RUNWAY_HALF`, `_TAXI_*`, `_DIAG_TAXI`, `_DIAG_TAXI_CAP`), side
  sprites `AIRPORT_ART_SIDE_STRIDE` (4) apart.
- `gfxinit.cpp` loads `airport_art.grf` after `airport_marks.grf`, and `media/baseset/CMakeLists.txt` copies it. The
  grf, nfo and png sit in the jgrpp tree, written by `airport_grf.py`.
- Pieces: `GetAirportPieceLayout` in `airport_modular.cpp`, which picks the ground and building per piece and
  neighbour ([airports-look.md](airports-look.md) Art). Buildings draw in the owner's company colour.
- Tug and bus: `AddAirportProps` in `airport_look.cpp` ([airports-look.md](airports-look.md) Props), with the owner's
  company palette.
