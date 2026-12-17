# Industry sizes

How an industry's size is kept, set and grown. What was agreed is in [industry-giants.md](design/industry-giants.md), the
parts, joins and checks in [industry-giants-blueprint.md](design/industry-giants-blueprint.md).
Read this before changing what an industry makes, how many workers it has, its layouts or the number of sites on a new map.

## Founding

- A player picks the size and sees the industry as a ghost first. The window, the rules and the parts are in
  [fund-window.md](ui/fund-window.md). Read it before changing what founding checks, levels, costs or draws.
- `ANY_INDUSTRY_LAYOUT` asks `CmdBuildIndustry` for the size in play (`IndustrySiteInPlay`), as councils, scripts and
  prospecting do. A layout index builds that layout and no other.
- `IndustryFundingCost` is the price of a size, its type's price times the size's founding share.

## Where it lives

- `src/industry_sizes.*`: the roles (factory, maker, farm), each type's founding shares and top share, the site an
  industry stands on, and how many of each size a new map gets. Other files take the shares from it.
- `src/industry_growth.*`: the monthly growth of output and site, and laying a site's tiles.
- `src/peeps/peep_crew.cpp`: `WorkLimit`, the tonnes a factory processes a peep day.
- `src/industry_fields.cpp`: the fields a farm of each size has, and what a town may take of them.

## What a size is

- A sized type has three layouts, smallest first. The layout an industry stands on is its size, so `selected_layout`
  holds it and no field saves it. The set's build fails for any other number of layouts.
- A share, in 256ths, is how much the industry makes against its type's table figure. A mine or farm's share is its
  production rates. A factory has none, so `Industry::work_share` holds it.
- A maker's or farm's share gives its output. A factory's gives the tonnes it processes a day, from the day figures in
  `CREW_FIGURES` (`src/peeps/peep_crew.cpp`). They follow what 250,000 people buy,
  not a map's population.
- A town farm is a farm on the tiny site. It never closes, fades or loses fields to its town, and grows to the small
  farm's output at most. `IsTownFarm` is the one test for it.

## Growth

- A maker or farm grows by a twentieth in a month that it sold over 80% of what it made, a factory in a month that it
  processed over 80% of its limit.
- A maker or factory that outgrew its site moves onto the next bigger layout over its own tiles, once the land round it
  is free and level. A farm's growth shows in its fields instead.
- The industry window shows the limit as "Processes up to N t a day".

## Testing

- `peeps_sites` is the test command (its `CC_HELP` string has the usage). `cases` runs a scene for each row of the
  blueprint, one scene by name.
- `ghost [spots] [type]` plans each size on many spots, founds some of them and compares ghost, cost and land with what
  stands. 300 spots for every type take about a minute.
- `cases`, `ghost`, `grow` and `found` change the world, so they run on a scratch save only, never in a sync test.
- `shoot` founds and photographs every site, so it needs a screen (`ui_shot.sh` with `UI_SHOT_START`).
