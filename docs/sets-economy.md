# Economy sets: industryset and houseset

Shared build rules are in [sets.md](sets.md).

## industryset/
- `src/industries.pnml` is the economy: accepted cargos, then one `INDUSTRY` row per type. `tools/firs_import.py` writes
  `src/firs/*.pnml` from FIRS at the Makefile's pinned commit, and its sheets download into the ignored `build/firs/`.
  Own art has a hand `.pnml` per industry from `OWN_LAYOUT` and `INDUSTRY_TILE` in `tile.pnml`.
- `tools/site_layouts.py` holds the three sites of each sized type and `tools/calm_sheet.py` calms the colours of the
  mill, mine, wells and refinery sheets ([industry-sizes.md](industry-sizes.md)).
- NML numbers industry tiles in file order, so add new industries at the end to keep old saves' tiles.
- The sand bank (`src/sand_bank.pnml`, tiles 212-215) draws its shoal as a childsprite over water ground, so the water
  keeps moving. Two vanilla oil rig tiles (24) build its dock. Art: `art/sand_bank/`, cut from `picked.png` by
  `tools/industrysets/sand_bank.py`, which keeps sand off each tile's outer sixth so the bank meets plain water softly.
- DESIGN.md, the mockups and the cut scripts call the axis running down and right on screen x, and the game calls it y.
  A tile at (1,0) in their grid goes at (0,1) in a `tilelayout`.
- Cargos: every default industry and Valuables are disabled. Default temperate slots stay for labels in use, so PASS
  stays the cargo peeps ride. New cargos take slots from 11 up. Every new cargo needs a class default vehicles refit to,
  or nothing carries it without a vehicle set.
- Production is plain `cargo_types` ratios with no callbacks, so the engine owns input stock and closes an intake at full stock.
  Every primary cargo starts at rate 16, read as its table amount. `min_cargo_distr` is 0 so small flows reach stations.
  A factory lists its main input first, and the badge `peeps/any_input` marks types that run on any one input. The
  main product comes first too, and a by-product such as slop is also listed in the engine
  ([design/slop.md](design/slop.md)).
- Units (DESIGN.md Demand model, Units): food, farm produce, raw milk, fuel, goods, medicine and mail have
  `capacity_multiplier: 10` and count 100 kg, 100 L or a 12.5 kg bag. Their `weight` counts per 10 units. Rates in
  `industries.pnml` count units and keep the old masses, so a refinery makes 7.5 units of fuel from 1,000 L of oil.
- Test: `test/run.sh <work dir> [months]` makes the `IndTest` AI fund every type and a bugo farm on a fixed-seed map,
  then shoots the end save on `:77`, since the null driver never runs queued screenshots. Players can fund raw
  industries there. The bugo farm stands on plains near a town. If the generated arable farm is far from a town, the
  AI funds a farm near the town first. It digs a canal basin and funds fishing grounds in it and at sea, and logs the
  sea tile farthest from land. `test/check.py <work dir>` fails on a type whose cargos differ from its `ECONOMY` table,
  a cargo no default vehicle carries, an unfunded type, a bugo farm that differs from the sheet, a canal basin that
  takes fishing grounds or refuses them with any error but the set's own, no fishing grounds funded at sea, or no sea
  12 tiles from land for an offshore platform.

## houseset/
- The 31 stores as industry types in `src/stores.pnml` (`STORE`, `STORE_TILE`), loaded beside ITL Houses, with no map
  generation or random founding. Badges: `peeps_role/*` for what a store sells, `peeps_look/*` (village, town, city) so
  the engine counts looks apart. Fund cost multipliers are placeholders.
- The civic buildings and offices (types 16-34, docs/design/civic-buildings.md) take no cargo but passengers and mail. Their
  `peeps_role/*` badges (church, town_hall, post_office, library, police, fire_station, offices) are what the engine reads.
- Art: `art/store_*/`, cut from the scenes in `tools/industrysets/stores.py`, and `art/store_civic_*/` from
  `tools/industrysets/civic.py`.
- The restaurant terrace (tile 10) draws from `store_restaurant_terrace_sprites.png`, cut by
  `tools/industrysets/terrace_sprites.py`: folded on frame 0, open on frame 1, which the engine sets while it draws
  visitors. `test/check.py` matches a tile against each of its cells.
- Test: `test/run.sh <work dir> [months]` has the `StoreTest` AI log each town's residents monthly and found each type
  in big towns and in the wild. `test/check.py` needs 4 months and fails on wrong tile cargos, a town
  short of its due stores, an unfoundable type, more than one new store a town a month, or a store seen whole in the
  shot that differs from its sprites (grey through recolour 804). A player's store needs free level land by a town road,
  which a city's middle lacks and a small town has for a few 2x2 stores, so the AI tries whole towns, each type once
  before any twice. A pick round each centre left the Supermarket and Department Store no site.
- The store test runs `StoreTest` at the top opcode budget. At the default a grown town's census takes most of the
  founding month, and stores founded late in it are still building sites in the screenshot.
- Quarter houses in `src/quarters.pnml` (docs/design/quarter-tiles.md), probability 0 so only the engine lays them.
  Art: `art/quarters/tiles/`, cut by `tools/industrysets/quarter_tiles.py`. The picker shows them under their names
  (Row Houses, Backyard, Allotments, Warehouse, Old Works, Sports Field) when `place_houses` allows.
- Container homes in `src/containers.pnml` (ids 52-55, badge `peeps_role/container_home`), probability 0 and kept out
  of the picker, so only the engine lays them for displaced residents ([local-authority.md](design/local-authority.md)
  Built). Art: `art/quarters/tiles/containers/`, group `containers` of `quarter_tiles.py`, whose `camp` command draws the
  block preview.
- Hotels in `src/hotels.pnml` (docs/design/hotels.md), badge `peeps_role/hotel`: Guesthouse (56) and Hotel (57-58)
  grow in towns as the engine allows hotels, Resort Hotel (59-62) has probability 0 and shows only in the picker. Art:
  `art/quarters/tiles/hotels/`, group `hotels` of `quarter_tiles.py`, whose `hotels <work> <out>` command draws each
  hotel on a street beside two houses at 4x.
- `make` runs nmlc through `tools/nmlc_badges.py`, which gives the houses' `badges` property a multi-tile function, since
  nmlc 0.9.0 asserts on badges of a multi-tile house. Drop the wrapper once an nml release fixes it.
- `test/run.sh` takes the game from `PEEPS_BINARY` when set, for a worktree without its own jgrpp build.
