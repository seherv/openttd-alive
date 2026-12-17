# Industries by region
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Agreed 2026-11-01 (user), step 5 of [world-generation-for-reach.md](world-generation-for-reach.md) (Industries). Read
before changing where industries are founded.

## Today

- `PlaceIndustry` (`industry_cmd.cpp`) tries a uniform `RandomTile()` per type, and only the greenhouse has a location
  rule (within 16 tiles of a town centre). Industries are placed after towns and their main roads (`genworld.cpp`).
- The land pass keeps no hill, plain or coast mask past `RunLandPass`, only the town site plan.
- The set has no quarry, no oil rig and no island type.

## Decided

- A tile's region is read from the land when an industry is placed, so it holds for industries founded during the
  game and prospected by players too: hills (high or rough ground), plains (low, flat ground and wide valleys), coast
  (near the sea), river banks, and islands (land not joined to the largest landmass). The scenario editor skips it.
- Coal and iron ore mines: hills and mountains.
- Forests: hillsides and lower mountain slopes (user, over the plains first planned).
- Arable, mixed, dairy and cotton farms: plains and wide valleys. The greenhouse stays near towns.
- Sand pits: low river banks and the coast.
- Oil wells: islands only, as most of Europe's oil is at sea (user). A map with no islands puts them on the coast.
- Fishing grounds: at sea near a coast, as now.
- Mills, plants, factories and food works: plains near towns. The oil refinery: the coast. A chain then crosses
  regions, with ore and coal brought down from the hills and oil brought by sea.
- Islands are rich: an industry founded on an island makes twice as much per worker (user), so its jobs stay at the
  mainland count for its base rate (2 jobs per unit of rate, [industry-workers-step-a-stage-6.md](industry-workers-step-a-stage-6.md)).

## Built

- Built 2026-11-02 (`src/worldgen/industry_regions.cpp`, commit cde0b98369): an `IndustryRegionScope` reads the region
  map at its first check and keeps it for a run of tries (generation, a founding in game, a prospect). Generation and
  prospecting draw candidate tiles from the type's region, and `CreateNewIndustryHelper` refuses a tile outside it
  with a region error. A type's region comes from its first produced cargo label, so a new type with a known cargo
  needs no table line.
- Thresholds (defaults picked 2026-11-02): hills are height 5 up or 25 sloped tiles of a 7x7 window, hillsides the
  hills up to height 12, plains below both with 12 sloped tiles at most. Coast is land within 6 tiles of sea that
  reaches the map edge, so lakes are not coast. River banks are within 3 tiles of river water, near a town within 32
  tiles (x plus y) of a town centre, which the user widened from 24 for the big factories (2026-12-04). On seeds 1, 7
  and 11, sites of the six sized factory types with no room to grow fell from 18 to 8 of about 240. Greenhouses keep
  24 tiles, as they feed their town's shops. An island is a landmass of 100 tiles or more other than the largest, rivers,
  canals and shore trees counted as land, so a few rocks never hold the oil wells.
- A region with under 64 core tiles falls back as an empty one does (default, 2026-11-19, jgrpp d05ee88d5c).
  A core tile is a tile whose 3x3 square lies wholly in the region. Hillsides fall back to hills, then anywhere.
  Plains near a town fall back to plains, then anywhere. The other regions fall back to anywhere, and islands to
  the coast. A very flat 128 map held a 70-tile rough ridge of hills that fit no mine, so coal, ore and forests had
  nowhere to stand. The count reads the live map, so terraforming in play can move a region across the line.
- Islands double output for types with a production rate: each crew's island flag is set when it starts and saved
  (v52), the daily output doubles and the rate per job halves, so jobs stay at the mainland count.
- Measured on hilly seeds 1, 7 and 11 at 1024 with our sets: 98.8% of industries with a region rule stand in it, 28%
  before. The rest sit on land their own building flattened, or were founded in game near a border. Placing every
  industry takes 78 to 86 ms, and the whole 3-seed run took 21 s before and after. Island crews make 2.0 times the
  mainland output per job at the same jobs.
- Islands are the oil fields (user, 2026-11-02): with one industry of a type per town, a type whose region is Island
  may stand several to a town on an island, 15 tiles or more from its own type instead (default picked, as their sparse
  layouts interleaved at 1 to 3 tiles). The mainland and other types keep the town rule.
- Oil wells placed against wanted on seeds 1, 7 and 11: 12 of 23, 7 of 23 and 4 of 22 with one per town, 19 of 19, 31
  of 31 and 21 of 21 now, nearest wells 15 to 32 tiles apart on seed 11. Placing every industry takes 83 to 88 ms as
  before. In game, wells fill an island at that spacing. Fishing grounds fall short as before.
- `art/worldgen/industry-regions-seed1.png` draws seed 1's regions and industries (`tools/worldgen/regions.py`).
