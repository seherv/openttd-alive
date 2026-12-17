# Quarter tiles and backyards

The tiles that city quarters need and ITL Houses lacks, for our house set: allotments, warehouses, old works, run-down
rows, a sports field, and backyards for the back plots that towns leave empty. Where quarters go is on
[world-generation-for-reach.md](world-generation-for-reach.md) Quarters. The back plots come from rule B on
[stranded-houses-and-town-reach.md](stranded-houses-and-town-reach.md).

## Asked (user)

- Quarter list per settlement type, 2026-10-29 (world-generation-for-reach.md). The quarter tiles first, homes only if
  ITL's numbers get in the way (TODO, own house set).
- Backyards for the plots rule B leaves empty (user, 2026-11-10: "i definitely want those"). Until they exist, those
  plots stay grass. People walk across them as across a footpath plot or open land, as the reach session put it to the
  user, since a refused plot can still be part of a longer open route through the block.

## Agreed (user, 2026-11-10, with the look pick)

- Each tile is a town building of our house set, as ITL's houses are: the town owns it, the engine lays it and never
  builds one at random, and removing it costs what a house of its size costs. Not industries, since none takes cargo.
- Roles through the `peeps_role` badges the engine reads today: run-down rows hold residents, warehouses and old works
  hold jobs, allotments and the sports field are parks peeps visit (`peeps_role/sight`), backyards hold nobody. A
  `peeps_quarter/<kind>` badge tells the engine which kind a type is.
- Backyards fill only rule B's empty back plots. The lawns growth leaves at random (`IsTownGardenPlot`) stay lawns, since
  step 3 of the reach work lines them up into walk-through gaps. A backyard is a house type of our set that walkers read
  as open land: `ClassifyWalkTile` tests a flag cached per house type, never a badge lookup per tile.
- Renewal swaps a backyard for a back house once the plot gets a way in, such as a passage beside it (user: yes).
- Sizes as in the sampler: warehouse 2x1, old works 2x2 with its chimney, rows of 1x1 houses, backyards and allotments
  1x1, sports field 2x2. Each 1x1 kind gets 3 or 4 variants, so a quarter does not repeat.

## Look round (picked `by_age`, 2026-11-10)

- Sampler: `tools/industrysets/quarters.py` draws one 7x6 tile scene holding all six kinds per look
  (`art/quarters/<look>/mockup.png`). Gemini redraws it at 2K with the city school as style reference, and `preview`
  lays each picture on OpenGFX grass at 1x and 2x in the game palette.
- `brick`: everything from about 1900. A brick goods shed with wooden loading doors, a brick works with a saw-tooth roof
  and a round chimney, soot-dark worker rows, backyards with sheds and washing lines, a hedged allotment colony with
  wooden huts, a grass pitch with a wooden stand.
- `by_age` (picked, try 1 is the style reference): each kind in the age it comes from. A pale steel logistics hall with a loading dock, the same
  brick works, rows in flaking ochre and grey plaster with satellite dishes, backyards with a plastic shed and a
  trampoline, allotments with painted huts and a greenhouse, an artificial pitch with floodlights and a clubhouse. The
  old works and rows sit with ITL's brick houses, and the warehouse district by the ring road reads modern.
- `concrete`: the 1960s to 80s. A concrete storehouse with shuttered bays, a disused concrete plant with rusty silos and
  a conveyor, a five storey prefab block as the run-down part (a block, not a row), yards of garages and bins, allotments
  behind chain-link with a polytunnel, a cinder track round a worn pitch with concrete terraces.
- Drawn 2026-11-10, two tries a look (`try_<n>.png` and its `_1x`/`_2x` previews), $0.61 in all. Shown to the user
  with the defects. Recommended `by_age` try 1: plaster rows and
  red clay roofs read continental, and the white hall keeps the warehouses apart from the old works at game size.
- Defects seen: no try keeps to the tile grid (fine for a look, since each tile is drawn on its own from the pick).
  Several add a kind twice on the backyard tiles (a second row, pitch or prefab block). `brick` rows read as a British
  terrace, and its goods shed blurs with the works. `concrete` try 0 drew a blue yard the cut takes for background.

## Build plan

1. Tile art (done): `quarter_tiles.py` draws each kind group on its own guide in the `by_age` look, on the tile grid, with
   `by_age/try_1.png` as the style reference: 3 or 4 variants each of rows, backyards and allotments, and one each of
   the warehouse, works and pitch. Each cut runs `grain` (docs/tools-gemini-art.md).
2. House set (done, `houseset/src/quarters.pnml`): the quarter types, probability 0 so towns never build them at random, roles and
   `peeps_quarter/<kind>` badges. All but backyards carry `HOUSE_FLAG_PROTECTED`, so renewal never replaces a quarter
   (`CanDeleteHouse` refuses the town, never a player). Backyards hold nobody and have a short minimum life.
3. Engine (done 2026-11-11): the quarter kind cached in `HouseRole` from its badge, backyards walkable in
   `ClassifyWalkTile`, no coverage tint, open land to the back-house rule, and `TryBuildTownBackyard` at the hook below.
   Renewal clears a backyard past its minimum life and runs `TryBuildTownHouse` on the plot, which builds a back house
   if the plot has a way in, else a backyard again. It passes an empty cleared area to the way-in check, since a
   backyard's plot is open land, and runs as growth: checks `PeepTownMayGrow`, so a home there registers a site.
4. Laying them (done 2026-11-11): zones by town size, at generation and in play, on
   [quarter-zones.md](quarter-zones.md).

## Build notes

- Step 1 art is in `art/quarters/tiles/`, and `quarter_1x.png` and `quarter_2x.png` there show it as one quarter.
- Row houses face as in `by_age/try_1.png`: door, windows and dishes on the front wall, with plain party gables on
  both ends, backyards behind them. Types 0-3 front the game's south-east, the first art.
- Rows and the warehouse hall face all four ways (2026-11-11). Rows 22-25 front SW, 26-29 NW, 30-33 NE, each the same
  four variants as 0-3 turned. Hall 34 fronts SW and 38 NE, both 1x2, and 36 NW, 2x1. The NW and NE ones show the
  rear wall, which the town draws plain.
- Badge class `peeps_front` (`ne`, `se`, `sw`, `nw`) names the side a row or hall fronts, and types 0-3 and 12 carry
  `se`. The engine reads it on the `jgrpp-facing` branch. Without that, bare `peeps` picks any facing, so the halls
  laid in a test district all stood back to the road.
- The works (14) was redrawn the same day with one broad slate roof, keeping the brick and the round chimney. It
  carries `peeps_front/sw`, since its cobbles and arched gable face the game's south-west.
- The works faces all four ways (2026-11-11): 40 fronts SE, 44 NW and 48 NE, each 2x2 with 14's figures and
  substitute. The NW and NE ones show the rear: plain brick, small windows, a steel door and no yard. Their guides
  in `works_se/`, `works_nw/` and `works_ne/` turn the SW guide, and the SW pick goes as the match reference.
  On seed 7 town 2 lays the SE one (`zones,map,101,works,883,932,2,2`), shot in `art/worldgen/zones_works_turned.png`.
- Gemini draws the turned sets from guides in `rows_sw/`, `rows_nw/`, `rows_ne/` and `halls/`, with the SE pick sent
  as a match reference (mirrored for SW, whose fronts mirror SE's).
- `quarter_tiles.py facings` writes `facings_1x.png` and `facings_2x.png`: every row and hall in its four facings side
  by side, the works beside the hall.
- Gemini enlarges pieces to fill a guide with room to spare: the first SW rows guide, 1:1 with its pairs spread,
  came back at 1.3 to 1.4 times guide scale and read softer once shrunk. Redrawn on a dense 4:3 guide laid as the
  SE one, it came back at 1.04 to 1.11, as crisp as SE.
- The grey row (the second variant) was drawn at about two storeys. Its guide now stands 20 high with three window
  rows. The SE, NW and NE picks were patched, not redrawn: `draw <group> <n> <dir> patch` sends the patched guide
  and the group's own pick and asks for only that house taller, saved as `gemini_patch.png`. The cut takes the
  `patch_layers` tiles from it and every other tile from `gemini_picked.png` against its old guide, so the other
  variants keep their sprites byte for byte.
- The four rounds cost about 1.03, 0.41, 0.21 and 0.21 USD, about 10 cents a picture: two tries each of the four
  sets and the works, two more works, then six more SW tries to clear the paving. The turned works, grey row
  patches and SW redraw cost 0.93 USD for nine pictures: one try each, two more for the rear works, whose first
  draws laid a dirt yard and reflections.
- The hall, the pitch and the backyards were redrawn on 2026-11-11: the hall in mid grey, since in pale steel it was
  the brightest thing on the map, and the pitch with lines a whole pixel wide, solid goal frames and an ochre
  clubhouse. A backyard's two back edges are an ankle-high box hedge, since every low fence prompt came back as
  head-high boards that read as a wall behind the row.

- Step 2 figures copy an original house's, except the population: rows the town houses (06), 30 people. Backyards and
  allotments the park (11), nobody. The sports field the stadium (20), nobody, as a park. The warehouse 12 and the
  works 24, the original warehouse's (18) 6 a tile, its goods dropped since stores take goods. `substitute` is that
  house where the size matches; the warehouse takes the office block (74) and the works the shopping mall (40), since
  nmlc wants one of the same size. Backyards substitute the town houses (06), since the engine reads a park
  substitute as a park, so until step 3 a backyard counts as a plain house of nobody, which a store or footpath may
  take. Backyards are the one kind renewal may replace, after a 5 year minimum life. The 1x2 halls substitute the
  hotel (07), the one original 1x2 house.
- The NML fix for multi-tile badges on master (#429) hands one list per tile to a function that takes one list (TODO,
  NML bug report), hence the wrapper (docs/sets-economy.md).
- In game (`art/quarters/tiles/ingame_1x.png`, placed by hand through the house picker beside ITL houses): rows stand a
  storey above ITL's detached houses. The shot predates the green cap at grass's top shade (docs/tools-gemini-art.md)
  and the 2026-11-11 redraw.
- Step 3: B's refusal `TownPlotKeepsWaysIn` (town_cmd.cpp), the one check in `TryBuildTownHouse` after
  `TryLayTownPassage`, refuses a plot with no way in and one that would take a neighbour's. Its refusal returns
  `TryBuildTownBackyard(t, tile)`, which covers every growth path: the extra house, bend corners, renewal and roadside
  houses. A backyard stays open land, so it takes no neighbour's way in, and one that keeps a neighbour's can stand by a
  street.
- `HouseRole::quarter` holds the badge kind, and `IsPeepBackyardHouse` is the per-type check. `TryBuildTownBackyard`
  draws its random bits only once a backyard type passes the fixed checks, so a game without our sets makes the same map.
- Backyards count in `num_houses` (5 in about 800 houses on a grown save) but are never a site, home, job or sight.
  Footpaths skip them, engine stores may take them, and the coverage tint reads them as open land.
- Renewal that clears an old back house with no way in now leaves a backyard, not an empty plot.
- Town growth reads its own backyard as clear land for a road. BuildRoad runs there without Auto, so the road clears
  it, after a test so a refused road leaves no bare plot. The close check, `HasPlotBeside`, the extra house count,
  the allow_house check and the random road block still read it as a house.
- A backyard shows the base set's building site until it is finished, as any house does, so a shot right after growth
  shows sites.
- Renewal tested on the standing save grown with `peeps_grow`, its founding checks lifted with `peeps_founding` and
  `peeps_needs` (`peeps_backyards mark|since` shows each marked plot's outcome): a held town renews nothing, a plot
  with no way in renews into a backyard again, and a town with room for a site grows a home through the site stages
  (town 242, 13 people). A plot with a way in where no home keeps its neighbours' ways in stays a backyard.
