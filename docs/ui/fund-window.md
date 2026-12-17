# Funding an industry: its size and its ghost (2026-12-16)

Status: built. Window B picked and giants can be bought (user, 2026-12-16).

The user (2026-12-16) wants to pick an industry's size when funding it, and to see it on the map before the click, as
roads, airports and ramps already show.

Sheet: `tools/mockups/fund_industry.py` draws it into `shots/fund_window.png`, from shots of a founded steel mill.

## Before

- Every funded industry that comes in sizes got the small site, at the full price of its type.
- The pointer marked one tile. The shape was drawn at random, and another shape was tried when the first did not fit.
- Most refusals said "site unsuitable", whatever was in the way.

## The window

A row per size under the recipe strip of [industry-window.md](industry-window.md), with its site, tonnes a day, jobs and
cost. A click on a row picks it. Scrapped: three size buttons over the figures of the pressed one, and a window that
names no size while keys and a pointer label do.

| Steel mill | Site | Inputs a day | Jobs | Cost |
|---|---|---|---|---|
| Small | 3x3 | 6 t | 150 | €278,320 |
| Middle | 6x4 | 12 t | 300 | €556,640 |
| Giant | 9x8 | 40 t | 990 | €1,837,347 |

The setting `raw_industry_construction` is 0 by default, so mines, wells, forests and farms are not in the list. 14
types are. 7 of those come in sizes: steel mill, refinery, plastics plant, dairy, abattoir, household goods, furniture.

## Rules

- Price is the only limit on a giant (user, 2026-12-16).
- Cost follows what the size can work: the type's price times the size's founding share in `industry_sizes`. For a
  factory the middle one costs the type's price and the small one half of it. A type that works from nothing hauled to it
  (a maker, such as a mine) asks 60% for its small site and 150% for its middle one, and a farm 50% and 167%.
- The ghost is the finished plant in its own colours, centred on the pointer, as see-through as an airport's.
- The click builds exactly the ghost, with no other shape tried.
- `[` and `]` change the size while placing, or the shape of a type without sizes. A type whose shapes have different
  tile counts works more on a big shape and less on a small one, so its row's figures follow the shape.
- On a bad spot the ghost stays, the blocked tiles get a red border and the label names what is in the way.
- Industries founded by councils, scripts and prospecting stay small. A council that pays half the cost of one pays half
  of the small size's price.
- The setting for mines and farms stays as it is. With it on, they get the same rows, and a farm never offers the tiny
  town site.

## Blueprint

### Cases

The window, by who founds and what:

| # | Case | Rows | What the click builds |
|---|---|---|---|
| W1 | a company, a factory or maker type | small, middle, giant | the picked row's layout |
| W2 | a company, a farm type (setting 1) | small, big | the picked row's layout |
| W3 | a company, a type without sizes | one row, "One size" | the shape in hand, from `[` and `]` |
| W4 | a company, a raw type to prospect (setting 2) | the one size prospecting gives | no ghost, Prospect posts at once |
| W5 | the editor | every layout of a sized type, the tiny farm included, no cost | the picked layout, with the editor's freedoms (`IndustryFoundingScope`) |
| W6 | a type its set does not allow now | as its type's | nothing, Fund is greyed and a tool in hand is put away |
| W7 | another type or row picked while Fund is on | the new type's | the ghost swaps at once |
| W8 | a setting or a set reload takes the type in hand off the list, or turns it to prospecting | the first type's, or the prospected size | the tool is put away when no click can found the type now in hand |

A size picked for one type stays picked for the next, or the nearest one it offers. The window opens on small.

The ghost, by the land and the refusal:

| # | Case | Ghost | Marks and label |
|---|---|---|---|
| L1 | flat free land | the plant | size, type and cost |
| L2 | a slope the site levels | the plant on levelled land, with the land round it at its new heights and its trees gone | as L1 |
| L3 | a slope it cannot level, as a road stands too near | the plant on foundations | as L1 |
| L4 | a type that needs the waterside, or a sea type | as L1 to L3 with no flat border, or on water | as L1 |
| L5 | the pointer near the map's edge | pushed inward until the whole site is on the map | as L1 |
| L6 | the pointer off the map or over a window | none | none |
| R1 | some tiles blocked: house, road, rail, station, industry, object, vehicle, water, bridge above, refused slope | the plant on the free tiles only, what stands on the blocked ones shows | red border on each blocked tile and on one the command names |
| R2 | the whole site refused: region, too near its own kind, one per town, town too small, water depth, deposit, fields | the plant on the free tiles, all of them unless R1 holds too | red border on every tile |
| R3 | refused for what stands beside the site (a house or stop in its ring) | as R2 | red border on the tile the command names |
| R4 | not enough money | as R2 | as R2, with the sum needed |
| R5 | no room for one more industry in the game | as R2 | as R2 |
| R6 | no town on the map | none, as an industry belongs to a town | as R2 |

The label of a refused site is always the reason the command gives first. A site with a blocked tile shows the land as it
lies, since the founding levels nothing until every tile is free. Any other refused site that levels its land shows it
levelled, as L2 does.

Left out: the sites of council, script and prospected industries show no ghost, since nobody aims them. Industries that
replace houses are the stock climates' banks and the stores towns build, which nobody funds in our games. A site's fields
are not in the ghost, as a farm picks them over weeks.

### Parts

| Part | Owns |
|---|---|
| `industry_sizes` | which sites a founder can pick (`IndustryLayoutsOffered`), and the price of a site (`IndustryFundingCost`) |
| `CmdBuildIndustry` | whether a site can stand, on one exact layout or on any |
| tile check in `industry_cmd.cpp` | why one tile cannot take one layout tile. A water tile a layout only checks is checked, never laid |
| ring check in `peep_ring.cpp` | why what stands beside a site refuses it, and on which tile |
| levelling in `industry_cmd.cpp` | whether a site levels and the corner heights it leaves |
| `CanLevelLand` in `terraform_cmd.cpp` | whether land can take a set of new heights, by the terraform command's own tile checks |
| `industry_ghost` | the origin under a pointer, the trial, the plan |
| `TileTrial` | tiles written for a trial and put back, for the airport's and this one |
| `drag_ghost` | drawing the plan, as for every other ghost |
| the fund window | the type, row, shape and seed in hand |

### Joins

| Meets | Owner | Why both agree |
|---|---|---|
| ghost and built layout | the window's layout, sent exact | a company's build takes that one layout and tries no other |
| ghost and built place | `IndustryOriginAt(tile, layout)` | hover and click both call it |
| ghost and built look (colour, shape number, random bits) | `SetIndustryLook` | `DoCreateNewIndustry` and the trial both call it with the window's seed. The colour a set does not decide comes from the seed, no longer from `Random()` |
| tonnes and jobs in the row and at the founding | `IndustryStartRate`, `PeepSiteFiguresOf` | the founding starts at the rate the row reads, through the same functions. A type whose shapes are all one size starts at a random rate, so its row shows the type's own figure |
| seed in hover and click | the window | drawn when the tool is picked up and after each build |
| price in the row, label, command, council and script | `IndustryFundingCost` | one function, no other reader of the type's base price |
| ghost and real levelling | `PlanIndustryLevelling` | it returns every corner's new height, or nothing when one step of the levelling would fail. The ghost writes those heights, and the build terraforms each corner to them |
| levelling and terraforming | `TerraformTile` | the plan and the terraform command ask the same function whether a tile can take its new corners. A tile that goes down several levels is asked about a tunnel at each level it passes |
| refusal and label | the command's test run | the label is the command's own error |
| refusal and marks | the tile check | the command stops at its first refusal, the ghost asks it for every tile. A refusal with no tile marks them all. The check never reads the company's money, so a poor company's ghost has no holes |
| what is laid and what stands | the tile check | the trial writes only tiles it passes, so it never overwrites half a bridge, station or house |
| ghost and map state | `TileTrial` | every tile it writes is kept first and put back in reverse order before the plan returns |
| hover and click in the editor | `IndustryFoundingScope` | both open it, so both found as nobody, past the rules a company has |
| rows and council, script and prospected builds | `CmdBuildIndustry` | `ANY_INDUSTRY_LAYOUT` is the game's choice, and it takes a sized type's small site |
| ghost and commands on a shared region map | `industry_ghost` | its held map is swapped in for its own plan only, so no command ever reads it |
| rows and what the command takes | `IndustryLayoutsOffered` | the window lists it and the command refuses a layout outside it |

### Data

- Layout in the command: any index, or `ANY_INDUSTRY_LAYOUT` for scripts and prospecting. The states are "this one" and
  "the game's choice", and the second takes the small site or tries every shape.
- A layout tile's answer is lay, check only (water a layout asks for) or blocked. A tile's check gives free, or a reason. The reasons are the game's own errors plus, in place of "site unsuitable":
  a bridge above, water where land is needed, land where water is needed, and a refused slope.
- The trial's industry lives outside the pool under index 0xFFFE, past the pool's 64,000. Its destructor sees no area, so
  it takes nothing off the map and no station or town hears of it. `IndustryID::Invalid()` is
  taken: the tile resolver reads it as "not built yet" and picks other sprites. Every drawer that looks an industry up by
  tile asks the trial first: `DrawTile_Industry`, `GetFoundation_Industry` and the resolver's variable 0x61.
- The trial gives its tiles random bits 0, and the built ones get real ones. No set of ours reads a tile's random bits in
  its looks. The sprite comparison below fails for one that does.
- The plan's area is the laid tiles plus each tile whose corners change height, in map order.
- The held region map depends on land, water and town centres. It is dropped when the tool is picked up, after a build
  and at each new day.

### Invariants

| Holds | Check |
|---|---|
| the ghost's sprites are the built plant's, once finished and, for a store, supplied | `peeps_sites ghost` plans, founds by the click's own call, finishes, captures and compares, for every type and size on L1 to L5, as a company and as the editor |
| the ghost's heights are the built land's | the same run, corner by corner |
| no levelling goes through a tunnel | the same run digs one halfway down a tile that drops two levels, and the plan must then level nothing |
| a plan changes nothing | the same run compares the map, both random states, the animated tiles and the count of industries before and after |
| an accepted ghost can be built, a refused one gives the command's reason | the same run, on 300 spots per size, most of them drawn where the type can stand |
| a refused ghost has a red border on each blocked tile and on one tile at least, an accepted one has none | the same run |
| the row's cost is what the company pays | the same run, from the company's money |
| the row's tonnes and jobs are the founded industry's | the same run, for every type whose start rate is not random |
| council, script and prospected sites stay small | `peeps_sites cases`, a scene each |
| a plan takes under 10 ms on a 1024 map past its first | timed in the same run |

### Skeleton

1. The command, price and offered sites, then `TileTrial`, the tile check, levelling, trial and plan, driven by
   `peeps_sites ghost` over every L and R row with no window. Every invariant runs here.
2. One picture per L and R row from the running game, against the sheet.
3. The window: hover, click, keys, then the rows. The rows start from `peeps` after branch `input-strip` is merged, since
   it puts the recipe strip (`RecipeStrip` in `industry_gui.cpp`) in this window.

### What the critic found

One round (2026-12-16) with 12 findings, all answered above: no town (R6), the trial industry's end, the editor, water a
layout only checks, levelling that stops halfway, trees on levelled land, money in the tile check, refusals in two rows
at once, weak checks, a tile's random bits, the price rule and test callers that asked for layout 0.
