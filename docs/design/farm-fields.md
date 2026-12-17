# Farm fields

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

How a farm's fields show its size, and what happens when a company or a town builds over them. Raised 2026-12-02:
the user picked fields as the farm's size ([industry-size-at-a-glance.md](industry-size-at-a-glance.md) Open), and
added that building rail across fields always felt like destroying the farm, as a train could never run through a
factory.

## Today

- At founding a farm tries 50 fields, each a rectangle of 4 to 7 tiles a side centred up to 16 tiles from the farm,
  planted where at least half the rectangle is open land (`PlantFarmField` in `src/industry_cmd.cpp`).
- After that it tries one more field on 1 in 8 production runs. A run comes every 256 landscape ticks, 3.5 game days at
  day length 76, so about one try a month. In a few years every farm fills the open land of its box, about 37 tiles a
  side, whatever it makes. Field area says nothing about output.
- Clearing a field costs `Price::ClearFields`, 25 times grass, and nothing more. The farm keeps its output. Towns build
  houses and roads over fields the same way. A field whose farm closed goes back to grass.

## Decided

- A farm shows its size by its fields (user, 2026-12-02). It plants up to a field area set by its output, few fields
  at half the table rate and many at 1.5 times, and stops there, so farms no longer all grow to the same box.
- A farm's fields form one block joined to its buildings, and it plants only on open land joined to that block, since
  clearing takes the cut-off part (below). A line built beside a farm bounds it. Two farms' fields never join, as they
  are separate industries (user, 2026-12-02). A farm keeps one tile of grass between its block and another farm's, so
  each block reads as one farm (pick).
- Fields block building like the farm's buildings (user, 2026-12-02, picked over taking fields per tile), since a line
  across fields always splits the farm and no train runs through a factory. Bridges are refused over fields too, since
  they shade the crops (user, 2026-12-02). Tunnels pass under, on flat farmland through the sunk rail tunnel
  ([city-transit.md](city-transit.md), up to 20 tiles between portals). Roads have no sunk tunnel, so a road goes round
  the farm, through a hillside tunnel, or the bulldozer clears a way.
- Only the bulldozer and the land purchase tool clear fields, and the rail and road tools refuse them (user,
  2026-12-02). The farm loses the tiles cleared and every field they cut off from its buildings. Fields plant only on
  open land, as today, so a farm never covers standing track or roads.
- Picks for clearing: a land price per tile well above today's 25 times grass, the farm's output drops by the share of
  fields it lost, and the bulldozer shows what the farm will lose before the click (UI, design pass before code).
- A growing town takes a field tile only on the block's outer rim, where it cuts no other field off, and only from
  an unserved farm (user, 2026-12-02, picked over towns growing round all fields). A farm whose crops a station picks
  up keeps its fields, as farms that sell their crops do not sell their land. A served farm beside a town stops it on
  that side, so the town fills in or starts a satellite past the farm ([town-sprawl.md](town-sprawl.md)). An
  unserved farm shrinks as the town spreads and loses that output, so a growing city eats its nearest unserved farms
  and its food comes from farther out. A farm whose last field goes closes.
- Fields are a tile type of their own, as buildings are (user, 2026-12-02). A builder that looks for open land skips
  them unless it names them. Picked over keeping them as clear ground with a list of every builder that must ask the
  field rules, where both critic rounds found builders the list missed, and over industry tiles, which stock code
  fixes at founding.
- A farm's buildings can always be reached by road or rail (user, 2026-12-02). Fields never close in the free ring
  round the buildings, or any other open land.
- The shapes below are signed off (user, 2026-12-02).

## Blueprint

Written 2026-12-02 from the Decided rules, reworked after both critic rounds and for fields as their own tile type.
Code paths: `PlantFarmField`, `ChangeIndustryProduction`, the destructor's field sweep and
`CheckIfIndustryTilesAreFree` in `src/industry_cmd.cpp`, the field parts of `src/clear_cmd.cpp` and
`src/clear_map.h`, which move to a new `src/fields_cmd.cpp` and `src/fields_map.h`, `CmdClearArea` in
`src/landscape.cpp`, `CmdBuildObject` in `src/object_cmd.cpp`, `CanBuildHouseHere`, `MakeTownHouse` and the house and
road site tests in `src/town_cmd.cpp` and `src/peeps/peep_town.cpp`, `IsPromenadeLand` in
`src/peeps/peep_promenade.cpp`, the ring in `src/peeps/peep_ring.cpp`, and the readers of clear tiles in 42 files
(small map, viewport map mode, NewGRF tile reads, walk zones, flooding, trees, scripts).

Rules the Decided list leaves open, picked here:
- The front stays open. A block wrapped all round its farm would leave no way for a road or track to reach the free
  ring beside its buildings. Each farm has a front, one face of its site, picked at founding among the faces whose
  lane holds no living field and that have open land for 60 fields behind them, the face toward its town first. A
  site with no such face is refused. Its own fields plant only behind the front, so the farmstead stands at the
  block's edge with its fields behind. The front lane, as wide as the site and its ring and 20 tiles long, takes no
  field of any farm.
- Ways in: a patch closes nothing in. Before a patch plants, P1 floods the open land of the farm's box grown by one
  tile, once as it is and once with the patch's tiles as walls. Walls are living fields of any farm, water, industry
  tiles but a store's and the map's edge, so roads, track, stations, houses, stores, trees, objects, shores and orphan
  fields count as a way through. A road can be built on a shore, and a tree growing on a shore turns it into a tree tile, so a shore
  wall would come and go. An orphan field turns to grass within days. When an area that was one piece falls into two,
  the patch is refused there and the next spot is tried. Every area inside the box stays
  whole, so every way across the box stays, and fields cut no tile off from the rest of the map, the farm's ring
  included. The front lane gives the ring its straight way out toward the town.
- Size: at founding a farm's size is 120 fields times the sum of its product rates over the sum of its type's table
  rates, so 60 at half and 180 at 1.5 times, the mixed farm's three products summed. Tune by playing. The size is
  saved on the industry in fields, since a rate step is near 4 fields and a size worked out from rates would replant
  most single losses. A loss sets it to the count after the loss, and the monthly change scales it with the rates.
- Planting keeps stock's patches: a rectangle of 4 to 7 tiles each way, one crop with a hedge round it. Each new patch
  joins the block at the open spot nearest the farmstead, and plants only its tiles that join, up to the size.
- Output follows a loss, not a letting go. Clearing, a town or a flood taking fields scales every rate by fields
  after over fields before. A farm letting go of fields after its output fell scales nothing.
- Price: a company pays `Price::ClearIndustry` (80 times grass) for each field the farm loses, cut-off ones included,
  so the cheap way to wreck a farm, clearing the ring of fields round its buildings, costs the whole farm.
- A farm site needs open land for 60 field tiles joined behind its front, or the farm is founded elsewhere.

### Cases

Living field: a field tile whose farm stands. An orphan field has none (the farm closed or the field was cut off)
and fades to grass within a few game days, as fields of a closed farm do today. N is the farm's field count.

| # | Who | What | Result |
|---|---|---|---|
| R1 | company bulldozer | a rim field | cleared at 1 field price, rates times (N-1)/N |
| R2 | company bulldozer | a strip across the block | far side orphaned, a field price for each field lost, rates scale by the share kept |
| R3 | company bulldozer | the last field | farm closes, or keeps rate 1 and replants when it is the last of its type |
| R4 | company buy land, one tile or a drag | a field | as R1 to R3, plus the land's price |
| R5 | company rail, road, station, canal, object, terraform, tree planting, tunnel portal, town founding | a living field | refused, "farm field in the way" |
| R6 | AI demolish | a living field | refused, and `ScriptTile::IsBuildable` says false |
| R7 | company or town bridge | over a living field | refused. Over an orphan field it builds |
| R8 | company sunk tunnel | under the block, portals off it | built, fields stay |
| R9 | town house, road or footpath | a rim field of an unserved farm | built, rates times (N-1)/N |
| R10 | town works of several tiles: house, hotel, footpath, promenade, join street, bridge, tunnel | rim fields of an unserved farm, each fine alone, that together cut a corner off | refused (user, 2026-12-03), taken one by one later while each is a rim. A 2x2 at the block's corner takes its 4 |
| R11 | town house, road, footpath or promenade | any field of a served farm | refused, the town grows elsewhere |
| R12 | town house, road, footpath or promenade | an unserved farm's field whose loss cuts others off | refused |
| R13 | flood | a living field | cleared, cut-off and loss scaling apply |
| R14 | disaster | a field | skipped, the field stays |
| R15 | game script, scenario editor | a living field | cleared at a flat price, cut-off and loss scaling apply |
| R16 | public road builder, map creation or editor | a farm's block | routes round it |
| R17 | industry founding | a site whose ring or own tiles hold a living field | refused |
| R18 | any | an orphan field | cleared at today's price |
| R19 | farm founding | open land behind its front | plants up to its size as one block outside every ring, station ring, lane and road scene, none under a bridge, a grass tile from other farms' fields |
| R20 | farm founding | room for fewer fields than its size starts with | site refused |
| R21 | farm founding | room for its starting fields, where the ways-in test can leave fewer | plants what fits, rates scaled to fields over size, and none replants from rate 1 as R3 |
| R22 | farm, monthly try | under its size, room left | plants up to its size |
| R23 | farm, monthly try | under its size, no room | plants nothing, its rates do not grow that month |
| R24 | farm, monthly try | over its size after its output fell | lets fields with open land beside them go down to its size, rates unchanged. A field walled by water and fields stays, so a farm by a lake may stay over its size |
| R25 | farm, monthly try | a field outside its block, left by any writer | lost, with loss scaling |
| R26 | farm closes | its fields | orphaned over its whole box |
| R27 | any terraform, the town's included | a living field's corner | refused for every builder |
| R28 | company bulldozer or buy land drag | before the click | red tint and a line per farm, one loss per drag ([farm-loss-preview.md](farm-loss-preview.md)) |
| R29 | company bulldozer | the block's last anchor | the whole block is lost, a field price for each field |
| R30 | farm founding | the town-side lane holds another farm's fields | the front takes another face with room, else the site is refused |
| R31 | lighthouse, transmitter, public road tunnel or bridge end at map creation | a living field | skips it |
| R32 | farm founding or monthly try | the nearest patch would close in open land: a grass pocket, a road's end, a station, a house | that patch is refused, the next spot is tried |
| R33 | farm founding or monthly try | a neck of land between two waters, or between water and an industry | fields leave a way through |
| R34 | farm founding or monthly try | a road or track crosses its box | fields plant beside it where they join the block, the line stays a way through |
| R35 | company house where `place_houses` allows one, editor or script house | living fields | a company is refused, only the bulldozer or a purchase takes a field. The editor and a script take them with what they cut off, as R15. Run in the R10 scenes |

Left out: snow and desert keep stock's checks, as the game is temperate. Industries without the plant-fields flag
plant none. Old saves keep their scattered fields, so the standing save is rebuilt, no repair code.

### Parts

- P0 Field tile (new, `src/fields_cmd.cpp`, `src/fields_map.h`, `TileType::Fields`). Owns the map bits (farm, crop,
  hedges, growth, no bridge above), the tile procs (drawing with hedges, crop growth, land info, the terraform refusal
  of a living field, the fade of an orphan to grass) and the readers that show a field or let it pass: small map,
  viewport map mode, NewGRF tile reads (reported as clear ground), `ScriptTile::IsFarmTile`, walk zones (crossed as
  clear ground, so planting changes no walk), the industry window's field count. An old save's fields become field
  tiles at load with their bits unchanged, and one under a bridge turns to grass.
- P1 Field rules (new, `src/industry_fields.cpp`). Owns the block (anchor and flood), the count, size, front and
  lane, the rim test, the ways-in test, served, `TownMayTakeFields` and `LoseFarmFields`, the only code that orphans
  fields of a living farm.
- P2 Field clearing (`ClearTile_Fields`). Owns who may clear a living field and its price. On execution it clears the
  tile and calls `LoseFarmFields` with loss scaling.
- P3 Bulldozer and buy land. `CmdClearArea` and `CmdBuildObject` for owned land pass a new `DoCommandFlag::ClearFields`
  to the clear. No other command sets it.
- P4 Paths that take fields. The town's house and road site tests (`src/town_cmd.cpp`, `src/peeps/peep_town.cpp`) and
  `IsPromenadeLand` accept a field tile when `TownMayTakeFields` says yes, the flood's switch in `src/water_cmd.cpp`
  takes one through `LandscapeClear`. Every other builder that looks for open land skips fields by their type.
- P5 Planting and letting go (founding, the monthly try). Through P1 alone.
- P6 Monthly change. Holds a field farm's growth in a month its try found no room.
- P7 The industry destructor sweeps P1's box.

### Joins

- Joined to the farm, owner P1. Anchors are this farm's fields beside a tile of its ring. The block is what a flood
  over this farm's fields reaches from the anchors, side by side, never corner to corner. Clearing, the rim test,
  planting, letting go and the checks call the same flood, so they cannot disagree. Before a flood the rim test
  looks at the tile's 8 neighbours and floods only when this farm's fields and ring tiles round it form more than one
  run. A ring tile counts as part of the block, so the last anchor always floods.
- Count and output, owner P1. The count is a scan of the farm's box every time, never a cache, so no writer can
  leave it stale. `LoseFarmFields` takes the tiles going and whether to scale. Scaling multiplies every rate by
  fields after over fields before, rounding up or down at random in proportion so single tiles add up, never under
  1.
- Open land, owner P0. Every reader that looks for open land tests for clear ground, and a field is not clear ground,
  so it skips fields unless P4 names it. A new builder written later skips them too.
- Ways in, owner P1. The before and after floods use the same walls and the same box, so a patch is refused exactly
  when it splits an area. A field that goes can close in only the grass it leaves, so letting go takes only a field
  with open land beside it, by the same walls. A company bulldozing a field with none beside it closes its own tile
  in, and a later industry or canal can finish a wall with fields, as with water. Two farms whose boxes overlap each
  judge a pocket by their own box's edge, so one can close land that only the other's check sees. `farm_check` names
  each such tile (user, 2026-12-03).
- Who clears, owner P2. Every command that removes a field reaches `ClearTile_Fields` through `LandscapeClear`, so
  one switch decides. Non-company clearers pay one flat price for any field, living or orphan, so a multi-tile
  command's test and execution cost the same when an earlier tile orphans a later one.
- Towns, owner P2 with P1's answer. A town refuses a served farm's field and a field whose loss cuts others off, in its
  test and its execution alike, since a top-level execution runs the test again first. Its one-tile answer,
  `TownMayTakeField`, is P1's works answer over one tile, asked as the town unless a company asks. So a company founding
  a town takes no field, and a script founds one only where the town's growth will build. It serves a town's roads
  that grow a tile at a time, and site searches.
- Works of several tiles, owner P1. Each asks `WorksMayTakeFields` over all its tiles. A house asks in
  `CanBuildHouseHere`, which every house path calls, hotels included. A footpath of two plots asks in
  `TryLayTownPassage`. A promenade asks in `PromenadeFits` for its road row with the spur it will lay. A town bridge
  asks for its two heads and a town tunnel for its two portals, in `BuildTownBridge` and `GrowTownWithTunnel`. A street
  that joins a road a few tiles on asks for its whole path in `TryJoinStreet`. The
  editor or a script takes any field, a company none, a town only an unserved farm's fields that cut off none outside
  the works. Each then takes its fields as one loss with `TakeWorksFields`, by the same flood, before it lays a tile. So
  each tile clear or footpath finds an orphan, the house's clear asserts hold, and no road row stops half laid (R10,
  R12, R35).
- Bridges and fields, P0 and P5. The bridge's below loop sends a field to `LandscapeClear`, which refuses a living
  one and clears an orphan to grass first, and planting refuses a tile under a bridge, so neither can make the other's
  state.
- Front and size, owner P1. Picked once at founding and saved on the industry, a byte and a `uint16_t` (one
  `XSLFI_PEEPS` bump claimed at build). Old saves load with the face toward the town and the size from the rates.
- Closing, owner P1. A loss that takes the last field asks the existing closure, unless the farm is closing already.
  When the type's last farm is protected, it keeps rate 1 and replants.
- Healing, owner P5. The monthly try starts with the flood it needs for planting, and loses every field outside the
  block, so a writer that skips P2 costs the farm at most a month of wrong fields.

### Data

| Part | States | Inputs |
|---|---|---|
| P2 clear | 8: orphan, company with flag, company without, town test, town execution, water, script or editor, other | field's farm, `_current_company`, flags with `Execute`, P1's town answer |
| P1 town answer | 4: not a field, served, cuts others, allowed | the tile, last month's transported, the flood |
| P1 works answer | 5: no living field, two farms, editor or script, company, town | the works' tiles, `_current_company`, `_game_mode`, the town answer over the area |
| P1 ways in | 2: splits an area, keeps every area whole | the box grown by one, the patch's tiles, walls of 4 kinds |
| P1 block | joined or cut off per field | the map in the box, the farm's tiles and ring |
| P5 try | 5: under size with room, under without, at size, over, fields outside | count, size from rates and table rates, the flood's edge |
| P1 front | 4 faces | saved byte |
| P1 size | fields | saved `uint16_t` on the industry |
| P1 served | 2 | any product transported last month |

- Box: the farm's site grown by 20 tiles each way, clamped to the map. The destructor sweeps the same box.
- Planting refuses: snow and desert as today, a tile not open land, any industry's ring (`InIndustryRing`), a station
  ring (`InStationRing`), a road scene (`TakesRoadCast`), a bridge above, any farm's lane, a tile within 1 of another
  farm's living field, a tile in front of its own front, a tile outside its box, a patch that splits an area (Ways
  in).

### Invariants

- I1 every living field is in its farm's block. I2 no living field lies under a bridge. I3 no living field touches
  another farm's living field, corners included. I4 every living field lies in its farm's box, behind its front, outside
  every industry ring and outside every farm's lane. Station rings and road scenes come later in play, so they refuse
  planting but are no invariant. I5 an open farm's rates are each at least 1, a rate the editor halves or types
  included. I6 right after its monthly try a farm's count is over its size only when no field can go alone, and under it
  only when no open land joins its block. I7 no field on the map belongs to an industry that is gone or plants no
  fields. I8 a farm's fields split no area of the open land the other walls leave. The Ways in flood of its box grown by
  one, run once without its fields and once with them, puts each area of the first in one area of the second. It is the
  planter's own test, so the two cannot disagree.
- Check: `farm_check` scans every field tile on the map for I1 to I4 and I7, and every farm for I5 and I8. The case
  test runs it after each row and checks I6 and I8 right after each try. Every founding in the case test also checks
  that no area of the box's open land split. Step 4 adds it to the standing tests' month lines with the rebuilt save,
  since an old save's scattered fields break I1 to I8 by the thousand.

### Skeleton

1. The field tile (P0) with today's planting and clearing: fields move to `TileType::Fields`, and each of the 42
   files that reads clear tiles gets its look. Check: a fresh map with farms looks as before (one screenshot), trees
   and lighthouses skip a field, the bulldozer clears it at today's price, and `regress.sh` passes. A canal still
   clears a field as today, and a bridge now clears the fields under it (it used to leave them), until step 2 refuses
   both on a living field. Industry levelling at map creation and the editor's rock and rough tools skip fields. One
   `XSLFI_PEEPS` bump, so an older build refuses the new saves.
2. Every rule crudely, with `farm_cases`: one scene per row but R28 on a test map with slopes and water, the mixed
   farm, the last farm of a type and a farm at the box's far edge, each printing its result and the `farm_check`
   line. A drain row runs a farm through 24 monthly tries at a lowered rate and checks its count settles at its size
   and its rates hold. One case creates a map with public roads on and runs `farm_check` over it. One screenshot of
   farms of three sizes for the user. A second bump for front and size.
3. The preview of what a farm loses (R28), [farm-loss-preview.md](farm-loss-preview.md).
4. Rebuild the standing save, add `peeps_farm check` to the month lines and their log check, regress, play.

### Shapes (signed off 2026-12-02)

A medium farm of 110 fields with its town to the north. F is the farm's buildings, r its ring, kept free for a road or
track, A to E patches, each one crop with a hedge round it. A farm of 60 fields stands about 9 tiles wide and 8 deep,
one of 180 about 15 by 13.

```
            ↑ town
        . . . . .     front lane, open 20 tiles
A A A A r r r r r B B B B
A A A A r F F F r B B B B
A A A A r F F . r B B B B
A A A A r r r r r B B B B
C C C C D D D D D E E E E
C C C C D D D D D E E E E
C C C C D D D D D E E E E
C C C C D D D D D E E E E
C C C C D D D D D E E E E
C C C C D D D D D E E E E
```

A company drags the bulldozer across the seventh row. The 39 fields past the strip are cut off and fade to grass (x).
The farm keeps 58 of 110, so its output falls to about half, and the company pays 52 field prices.

```
A A A A r r r r r B B B B
A A A A r F F F r B B B B
A A A A r F F . r B B B B
A A A A r r r r r B B B B
C C C C D D D D D E E E E
C C C C D D D D D E E E E
- - - - - - - - - - - - -
x x x x x x x x x x x x x
x x x x x x x x x x x x x
x x x x x x x x x x x x x
```

A town (T, its street =) takes the west column over the years while the farm goes unserved, one rim field at a time,
and the output falls to 100/110. Served, the same farm stops the town at its hedge, and the town grows elsewhere.

```
= T T T A A A r r r r r B B B B
= T T T A A A r F F F r B B B B
= T T T A A A r F F . r B B B B
= T T T A A A r r r r r B B B B
= T T T C C C D D D D D E E E E
= T T T C C C D D D D D E E E E
= T T T C C C D D D D D E E E E
= T T T C C C D D D D D E E E E
= T T T C C C D D D D D E E E E
= T T T C C C D D D D D E E E E
```

Two farms keep one grass tile between their fields, corners included. The second sketch is a corner touch, refused.

```
1 1 1 1 . 2 2 2 2
1 1 1 1 . 2 2 2 2
1 1 1 . . 2 2 2 2
1 1 1 . 2 2 2 2 2
1 1 1 . 2 2 2 2 2

1 1 . .
. . 2 2
```
